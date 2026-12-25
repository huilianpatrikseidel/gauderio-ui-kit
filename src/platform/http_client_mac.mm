#if defined(__APPLE__)

#include "guik/platform/http_client.hpp"

#import <Foundation/Foundation.h>

#include <filesystem>
#include <vector>

namespace gauderio::ui {

HttpResponse httpGet(std::string_view url, const HttpRequestOptions& opts) {
    HttpResponse resp;
    @autoreleasepool {
        NSString* urlStr = [[NSString alloc] initWithBytes:url.data()
                                                    length:url.size()
                                                  encoding:NSUTF8StringEncoding];
        NSURL* nsUrl = urlStr ? [NSURL URLWithString:urlStr] : nil;
        if (!nsUrl) {
            resp.error = "Invalid URL";
            return resp;
        }

        const NSTimeInterval timeoutSec = (opts.timeout_ms > 0 ? opts.timeout_ms : 15000) / 1000.0;
        NSMutableURLRequest* req = [NSMutableURLRequest requestWithURL:nsUrl
                                                           cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                                       timeoutInterval:timeoutSec];
        NSString* uaStr = [[NSString alloc] initWithBytes:opts.user_agent.data()
                                                   length:opts.user_agent.size()
                                                 encoding:NSUTF8StringEncoding];
        if (uaStr) [req setValue:uaStr forHTTPHeaderField:@"User-Agent"];

        dispatch_semaphore_t sem = dispatch_semaphore_create(0);
        __block NSData* recData = nil;
        __block NSURLResponse* recResp = nil;
        __block NSError* recErr = nil;

        NSURLSessionConfiguration* cfg = [NSURLSessionConfiguration ephemeralSessionConfiguration];
        NSURLSession* session = [NSURLSession sessionWithConfiguration:cfg];
        NSURLSessionDataTask* task = [session dataTaskWithRequest:req
                                                completionHandler:^(NSData* data, NSURLResponse* response, NSError* error) {
            recData = data;
            recResp = response;
            recErr = error;
            dispatch_semaphore_signal(sem);
        }];
        [task resume];
        dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
        [session finishTasksAndInvalidate];

        if (recErr) {
            resp.error = [[recErr localizedDescription] UTF8String];
            return resp;
        }
        if ([recResp isKindOfClass:[NSHTTPURLResponse class]]) {
            resp.status_code = static_cast<int>([(NSHTTPURLResponse*)recResp statusCode]);
        }
        if (recData && resp.status_code >= 200 && resp.status_code < 300) {
            if (recData.length > opts.max_memory_bytes) {
                resp.error = "Response too large";
                return resp;
            }
            const auto* ptr = static_cast<const uint8_t*>(recData.bytes);
            resp.body.assign(ptr, ptr + recData.length);
        } else if (resp.status_code < 200 || resp.status_code >= 300) {
            resp.error = "HTTP " + std::to_string(resp.status_code);
        }
    }
    return resp;
}

HttpDownloadResult httpDownloadFile(std::string_view url,
                                    const std::string& dest_utf8_path,
                                    const HttpRequestOptions& opts,
                                    HttpProgressCallback on_progress,
                                    const CancellationToken* cancel) {
    HttpDownloadResult res;
    if (dest_utf8_path.empty()) {
        res.error = "Empty destination path";
        return res;
    }
    if (cancel && cancel->isCancelled()) {
        res.cancelled = true;
        return res;
    }

    @autoreleasepool {
        NSString* urlStr = [[NSString alloc] initWithBytes:url.data()
                                                    length:url.size()
                                                  encoding:NSUTF8StringEncoding];
        NSURL* nsUrl = urlStr ? [NSURL URLWithString:urlStr] : nil;
        if (!nsUrl) {
            res.error = "Invalid URL";
            return res;
        }

        const std::filesystem::path fspath(std::u8string_view(
            reinterpret_cast<const char8_t*>(dest_utf8_path.data()), dest_utf8_path.size()));
        std::error_code ec;
        if (fspath.has_parent_path()) {
            std::filesystem::create_directories(fspath.parent_path(), ec);
        }

        const NSTimeInterval timeoutSec = (opts.timeout_ms > 0 ? opts.timeout_ms : 30000) / 1000.0;
        NSMutableURLRequest* req = [NSMutableURLRequest requestWithURL:nsUrl
                                                           cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                                       timeoutInterval:timeoutSec];
        NSString* uaStr = [[NSString alloc] initWithBytes:opts.user_agent.data()
                                                   length:opts.user_agent.size()
                                                 encoding:NSUTF8StringEncoding];
        if (uaStr) [req setValue:uaStr forHTTPHeaderField:@"User-Agent"];

        dispatch_semaphore_t sem = dispatch_semaphore_create(0);
        __block NSURLResponse* recResp = nil;
        __block NSError* recErr = nil;
        __block int copiedStatus = 0;
        __block uint64_t copiedBytes = 0;
        __block std::string copyError;
        const std::filesystem::path destCopy = fspath;

        NSURLSessionConfiguration* cfg = [NSURLSessionConfiguration ephemeralSessionConfiguration];
        NSURLSession* session = [NSURLSession sessionWithConfiguration:cfg];
        NSURLSessionDownloadTask* task = [session downloadTaskWithRequest:req
                                                        completionHandler:^(NSURL* location, NSURLResponse* response, NSError* error) {
            recResp = response;
            recErr = error;
            if (!error && [response isKindOfClass:[NSHTTPURLResponse class]]) {
                copiedStatus = static_cast<int>([(NSHTTPURLResponse*)response statusCode]);
                if (copiedStatus >= 200 && copiedStatus < 300 && location) {
                    const char* tmpPath = [[location path] UTF8String];
                    if (tmpPath) {
                        std::error_code copyEc;
                        std::filesystem::remove(destCopy, copyEc);
                        const std::string_view tmpView(tmpPath);
                        const std::filesystem::path srcPath(std::u8string_view(
                            reinterpret_cast<const char8_t*>(tmpView.data()), tmpView.size()));
                        std::filesystem::copy_file(srcPath, destCopy,
                                                   std::filesystem::copy_options::overwrite_existing, copyEc);
                        if (copyEc) {
                            copyError = copyEc.message();
                        } else {
                            copiedBytes = std::filesystem::file_size(destCopy, copyEc);
                        }
                    } else {
                        copyError = "Missing downloaded file";
                    }
                }
            }
            dispatch_semaphore_signal(sem);
        }];
        [task resume];

        while (dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC)) != 0) {
            if (cancel && cancel->isCancelled()) {
                [task cancel];
                res.cancelled = true;
                dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC));
                break;
            }
            if (on_progress && task.countOfBytesReceived > 0) {
                const uint64_t total = task.countOfBytesExpectedToReceive > 0
                    ? static_cast<uint64_t>(task.countOfBytesExpectedToReceive) : 0;
                on_progress(static_cast<uint64_t>(task.countOfBytesReceived), total);
            }
        }
        [session finishTasksAndInvalidate];

        if (res.cancelled) {
            std::filesystem::remove(fspath, ec);
            return res;
        }
        if (recErr) {
            res.error = [[recErr localizedDescription] UTF8String];
            return res;
        }
        if ([recResp isKindOfClass:[NSHTTPURLResponse class]]) {
            res.status_code = static_cast<int>([(NSHTTPURLResponse*)recResp statusCode]);
        } else {
            res.status_code = copiedStatus;
        }
        if (res.status_code < 200 || res.status_code >= 300) {
            res.error = "HTTP " + std::to_string(res.status_code);
            return res;
        }
        if (!copyError.empty()) {
            res.error = std::move(copyError);
            return res;
        }
        res.bytes_written = copiedBytes;
        if (on_progress) on_progress(res.bytes_written, res.bytes_written);
    }
    return res;
}

} // namespace gauderio::ui

#endif
