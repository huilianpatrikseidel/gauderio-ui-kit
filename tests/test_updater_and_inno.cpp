#include <catch2/catch_test_macros.hpp>

#include "guik/guik.hpp"
#include "guik/core/splash_shader_cpu.hpp"

#include <cmath>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

#if defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  include <windows.h>
#endif

TEST_CASE("Sha256 matches FIPS 180-4 test vectors and streams files", "[core][crypto]") {
    REQUIRE(guik::sha256Hex("") ==
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    REQUIRE(guik::sha256Hex("abc") ==
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    REQUIRE(guik::sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    const auto tmp = std::filesystem::temp_directory_path() / "guik_test_sha256.bin";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        ofs << "abc";
    }
    const auto u8 = tmp.u8string();
    const std::string pathUtf8(reinterpret_cast<const char*>(u8.data()), u8.size());
    REQUIRE(guik::sha256File(pathUtf8) ==
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    std::error_code ec;
    std::filesystem::remove(tmp, ec);
}

TEST_CASE("SemVer parsing and comparison handles 3-part and 4-part builds", "[platform][updater]") {
    auto v100 = guik::SemVer::parse("1.0.0");
    auto v100_1 = guik::SemVer::parse("v1.0.0.1");
    auto v100_145 = guik::SemVer::parse("v1.0.0.145");
    auto v101 = guik::SemVer::parse("1.0.1");
    auto v110 = guik::SemVer::parse("1.1.0-rc1");

    REQUIRE(v100.has_value());
    REQUIRE(v100_1.has_value());
    REQUIRE(v100_145.has_value());
    REQUIRE(v101.has_value());
    REQUIRE(v110.has_value());

    REQUIRE(*v100 < *v100_1);
    REQUIRE(*v100_1 < *v100_145);
    REQUIRE(*v100_145 < *v101);
    REQUIRE(*v101 < *v110);

    REQUIRE_FALSE(guik::SemVer::parse("").has_value());
    REQUIRE_FALSE(guik::SemVer::parse("abc").has_value());
    REQUIRE_FALSE(guik::SemVer::parse("1.2.").has_value());
}

TEST_CASE("UpdateManifest parses GitHub latest.json with localized changelog fallback", "[platform][updater]") {
    constexpr std::string_view kManifest = R"JSON({
        "version": "1.2.0",
        "release_date": "2026-12-20",
        "release_notes_url": "https://github.com/huilianpatrikseidel/exif-gui-editor/releases/tag/v1.2.0",
        "changelog": {
            "en-US": "- Faster video writes",
            "pt-BR": "- Gravação mais rápida em vídeos"
        },
        "assets": {
            "windows_x64": {
                "url": "https://github.com/huilianpatrikseidel/exif-gui-editor/releases/download/v1.2.0/ExifGuiEditor_Setup.exe",
                "sha256": "AABBCCDD",
                "size_bytes": 123456,
                "installer_args": "/SILENT /CLOSEAPPLICATIONS /RESTARTAPPLICATIONS"
            },
            "macos_universal": {
                "url": "https://github.com/huilianpatrikseidel/exif-gui-editor/releases/download/v1.2.0/ExifGuiEditor.dmg",
                "sha256": "11223344",
                "size_bytes": 987654
            },
            "linux_flatpak": {
                "flathub_id": "io.github.huilianpatrikseidel.ExifGuiEditor",
                "url": "https://flathub.org/apps/io.github.huilianpatrikseidel.ExifGuiEditor"
            }
        }
    })JSON";

    std::string err;
    const auto m = guik::UpdateManifest::parseJson(kManifest, &err);
    REQUIRE(m.has_value());
    REQUIRE(err.empty());
    REQUIRE(m->version == "1.2.0");
    REQUIRE(m->windows_x64.sha256 == "aabbccdd");
    REQUIRE(m->windows_x64.size_bytes == 123456u);
    REQUIRE(m->linux_flatpak.flathub_id == "io.github.huilianpatrikseidel.ExifGuiEditor");
    REQUIRE(m->changelogForLocale("pt-BR") == "- Gravação mais rápida em vídeos");
    REQUIRE(m->changelogForLocale("fr-FR") == "- Faster video writes");

    REQUIRE_FALSE(guik::UpdateManifest::parseJson("{bad json").has_value());
    REQUIRE_FALSE(guik::UpdateManifest::parseJson(R"({"release_date":"2026"})").has_value());
}

TEST_CASE("UpdateDialog parses Keep-a-Changelog Markdown into structured blocks", "[widgets][overlays][updater]") {
    constexpr std::string_view kMd =
        "### Added\n"
        "- **Batch GPS interpolation** with `Neighbours` and [GPX](https://example.org) tracks.\n"
        "* Offline OpenStreetMap tile cache\n"
        "\n"
        "### Fixed\n"
        "- Fixed high-DPI scrollbar clipping\n"
        "\n"
        "General summary line.\n";

    const auto blocks = guik::UpdateDialog::parseChangelogBlocks(kMd);
    REQUIRE(blocks.size() == 6u);
    REQUIRE(blocks[0].kind == guik::ChangelogBlockKind::Heading);
    REQUIRE(blocks[0].text == "Added");
    REQUIRE(blocks[1].kind == guik::ChangelogBlockKind::Bullet);
    REQUIRE(blocks[1].text == "Batch GPS interpolation with Neighbours and GPX tracks.");
    REQUIRE(blocks[2].kind == guik::ChangelogBlockKind::Bullet);
    REQUIRE(blocks[2].text == "Offline OpenStreetMap tile cache");
    REQUIRE(blocks[3].kind == guik::ChangelogBlockKind::Heading);
    REQUIRE(blocks[3].text == "Fixed");
    REQUIRE(blocks[4].kind == guik::ChangelogBlockKind::Bullet);
    REQUIRE(blocks[4].text == "Fixed high-DPI scrollbar clipping");
    REQUIRE(blocks[5].kind == guik::ChangelogBlockKind::Paragraph);
    REQUIRE(blocks[5].text == "General summary line.");
}

TEST_CASE("AboutDialog defaults engine_tag empty and renders extra_info_rows cleanly", "[widgets][overlays]") {
    guik::AboutDialogDesc def;
    REQUIRE(def.engine_tag.empty());

    guik::ApplicationContext app({.headless = true});
    guik::OffscreenSdfRenderer renderer;
    REQUIRE(renderer.initialize());
    const auto surf = renderer.createSurface(nullptr, 800, 600, false);

    guik::AboutDialog dlg(&app);
    dlg.setBoundsDirect({0.0f, 0.0f, 800.0f, 600.0f});
    def.app_name = "exif gui editor";
    def.subtitle = "Batch photos and videos Exif editor";
    def.version_text = "v1.0.0.1";
    def.copyright_text = "© 2026 Huilian Patrik Seidel";
    def.license_text = "GNU LGPL v3";
    def.extra_info_rows = {{"ExifTool", "13.68"}};
    dlg.setInfo(def);
    dlg.open();

    guik::DrawList dl;
    dlg.onRender(dl, app.tokens());
    const auto stats = renderer.renderFrame(surf, dl, app.tokens().color.bg.canvas, 1.0f);
    REQUIRE(stats.draw_calls > 10);

    renderer.destroySurface(surf);
    renderer.shutdown();
}

TEST_CASE("CPU Splash shader renders all 6 OKLCH patterns cleanly for Inno Setup and Offscreen renderer", "[core][splash]") {
    const auto bg = guik::splash_cpu::rgb8ToSrgb(0x101116u);
    const auto acc_blue = guik::splash_cpu::rgb8ToSrgb(0x2B64EBu);
    const auto acc_orange = guik::splash_cpu::rgb8ToSrgb(0xFF6600u);

    REQUIRE(guik::splash_cpu::resolvePatternIndexForAccent(acc_blue) == 1);   // AuroraFlow
    REQUIRE(guik::splash_cpu::resolvePatternIndexForAccent(acc_orange) == 0); // SilkRibbons

    std::vector<uint8_t> buf(64u * 128u * 4u, 0u);
    for (int pat = 1; pat <= 6; ++pat) {
        const auto pal = guik::splash_cpu::buildPalette(acc_blue, pat, false);
        guik::splash_cpu::renderSplashBgra32(
            buf.data(), 64, 128, 64 * 4, bg, pal, 1.6f, false,
            guik::splash_cpu::MaskMode::VerticalSidebar);

        bool sawNonBg = false;
        for (size_t i = 0; i < buf.size(); i += 4) {
            REQUIRE(buf[i + 3] == 255u);
            if (buf[i] != 0x16u || buf[i + 1] != 0x11u || buf[i + 2] != 0x10u) {
                sawNonBg = true;
            }
        }
        REQUIRE(sawNonBg);
    }
}

#if defined(_WIN32)
namespace {

struct LoopbackHttpServer {
    SOCKET listen_sock{INVALID_SOCKET};
    uint16_t port{0};
    std::atomic<bool> stop{false};
    std::thread worker;
    std::unordered_map<std::string, std::string> routes;

    bool start() {
        WSADATA wsa{};
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;
        listen_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listen_sock == INVALID_SOCKET) return false;

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0; // OS assigns ephemeral port
        if (bind(listen_sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
            closesocket(listen_sock);
            listen_sock = INVALID_SOCKET;
            return false;
        }
        int len = sizeof(addr);
        if (getsockname(listen_sock, reinterpret_cast<sockaddr*>(&addr), &len) == SOCKET_ERROR) {
            closesocket(listen_sock);
            listen_sock = INVALID_SOCKET;
            return false;
        }
        port = ntohs(addr.sin_port);
        if (listen(listen_sock, 8) == SOCKET_ERROR) {
            closesocket(listen_sock);
            listen_sock = INVALID_SOCKET;
            return false;
        }

        worker = std::thread([this]() {
            while (!stop.load(std::memory_order_acquire)) {
                fd_set rfds;
                FD_ZERO(&rfds);
                FD_SET(listen_sock, &rfds);
                timeval tv{0, 25000}; // 25ms poll so destructor exits promptly
                const int sel = select(0, &rfds, nullptr, nullptr, &tv);
                if (sel <= 0) continue;

                SOCKET cli = accept(listen_sock, nullptr, nullptr);
                if (cli == INVALID_SOCKET) continue;

                char req[2048]{};
                const int n = recv(cli, req, sizeof(req) - 1, 0);
                if (n > 0) {
                    std::string_view reqSv(req, static_cast<size_t>(n));
                    std::string path = "/";
                    const size_t sp1 = reqSv.find(' ');
                    if (sp1 != std::string_view::npos) {
                        const size_t sp2 = reqSv.find(' ', sp1 + 1);
                        if (sp2 != std::string_view::npos) {
                            path = std::string(reqSv.substr(sp1 + 1, sp2 - sp1 - 1));
                        }
                    }

                    std::string resp;
                    if (const auto it = routes.find(path); it != routes.end()) {
                        resp = "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: " +
                               std::to_string(it->second.size()) + "\r\nConnection: close\r\n\r\n" + it->second;
                    } else {
                        resp = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                    }
                    send(cli, resp.data(), static_cast<int>(resp.size()), 0);
                }
                closesocket(cli);
            }
        });
        return true;
    }

    ~LoopbackHttpServer() {
        stop.store(true, std::memory_order_release);
        if (listen_sock != INVALID_SOCKET) {
            closesocket(listen_sock);
            listen_sock = INVALID_SOCKET;
        }
        if (worker.joinable()) worker.join();
        WSACleanup();
    }
};

LRESULT CALLBACK SimulatedVclPanelProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_PAINT && wParam != 0) {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        // Simulate VCL TCustomPanel.Paint overwriting background with COLOR_SIDEBAR_BG (#101116)
        HBRUSH bgBrush = CreateSolidBrush(RGB(0x10, 0x11, 0x16));
        FillRect(hdc, &rc, bgBrush);
        DeleteObject(bgBrush);

        // Simulate white transparent TLabel glyph strokes drawn on top
        RECT textRc{18, 24, 90, 44};
        HBRUSH txtBrush = CreateSolidBrush(RGB(248, 244, 242));
        FillRect(hdc, &textRc, txtBrush);
        DeleteObject(txtBrush);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

TEST_CASE("WinHTTP client and UpdateManager verify loopback manifests, downloads, and SHA-256 mismatches", "[platform][updater][loopback]") {
    const std::string payload(8192, 'G');
    const std::string validHash = guik::sha256Hex(payload);
    const std::string badHash(64, '0');

    LoopbackHttpServer srv;
    REQUIRE(srv.start());
    const std::string baseUrl = "http://127.0.0.1:" + std::to_string(srv.port);

    srv.routes["/payload.bin"] = payload;
    srv.routes["/latest_bad_hash.json"] =
        R"({"version":"2.0.0","release_date":"2026-12-14","changelog":{"en-US":"Test release"},)"
        R"("assets":{"windows_x64":{"url":")" + baseUrl + R"(/payload.bin","sha256":")" + badHash +
        R"(","size_bytes":)" + std::to_string(payload.size()) + R"(}}})";

    // 1. Direct httpGet
    const auto getRes = guik::httpGet(baseUrl + "/latest_bad_hash.json");
    REQUIRE(getRes.ok());
    REQUIRE(getRes.status_code == 200);
    const std::string bodyText(getRes.body.begin(), getRes.body.end());
    REQUIRE(bodyText.find("\"2.0.0\"") != std::string::npos);

    // 2. Direct httpDownloadFile + SHA-256 verification
    const auto dlPath = std::filesystem::temp_directory_path() / "guik_loopback_dl.bin";
    const auto u8 = dlPath.u8string();
    const std::string dlPathUtf8(reinterpret_cast<const char*>(u8.data()), u8.size());
    uint64_t lastDownloaded = 0;
    const auto dlRes = guik::httpDownloadFile(
        baseUrl + "/payload.bin", dlPathUtf8, {},
        [&](uint64_t got, uint64_t) { lastDownloaded = got; });
    REQUIRE(dlRes.ok());
    REQUIRE(lastDownloaded == payload.size());
    REQUIRE(guik::sha256File(dlPathUtf8) == validHash);
    std::error_code ec;
    std::filesystem::remove(dlPath, ec);

    // 3. Full UpdateManager async check -> Available -> corrupted SHA-256 download -> Error
    guik::ApplicationContext app({.headless = true});
    guik::UpdateManager mgr(app);
    guik::UpdateConfig cfg;
    cfg.app_slug = "GuikTestApp";
    cfg.app_name = "GUIK Test";
    cfg.current_version = "1.0.0";
    cfg.manifest_url = baseUrl + "/latest_bad_hash.json";
    mgr.setConfig(cfg);

    mgr.checkForUpdates(/*silent=*/false);
    for (int i = 0; i < 200 && mgr.state() != guik::UpdateState::Available && mgr.state() != guik::UpdateState::Error; ++i) {
        app.pumpOnce(10.0f);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(mgr.state() == guik::UpdateState::Available);
    REQUIRE(mgr.latestManifest().has_value());
    REQUIRE(mgr.latestManifest()->version == "2.0.0");

    mgr.startDownloadAndInstall();
    for (int i = 0; i < 300 && mgr.state() != guik::UpdateState::Error && mgr.state() != guik::UpdateState::Installing; ++i) {
        app.pumpOnce(10.0f);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(mgr.state() == guik::UpdateState::Error);
    REQUIRE(mgr.lastError().find("SHA-256") != std::string::npos);
}

TEST_CASE("guik_inno_splash.dll composites live shader behind VCL TPanel background and white text", "[platform][inno]") {
    HMODULE dll = LoadLibraryW(L"guik_inno_splash.dll");
    REQUIRE(dll != nullptr);

    using AttachFn = int32_t(__stdcall*)(HWND, uint32_t, uint32_t, int32_t, int32_t);
    using DetachFn = void(__stdcall*)(HWND);
    auto attachFn = reinterpret_cast<AttachFn>(GetProcAddress(dll, "GuikSplashAttach"));
    auto detachFn = reinterpret_cast<DetachFn>(GetProcAddress(dll, "GuikSplashDetach"));
    REQUIRE(attachFn != nullptr);
    REQUIRE(detachFn != nullptr);

    WNDCLASSW wc{};
    wc.lpfnWndProc = SimulatedVclPanelProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"GuikTestInnoSidebarPanelClass";
    RegisterClassW(&wc);

    constexpr int kW = 160;
    constexpr int kH = 320;
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_POPUP,
                                0, 0, kW, kH, nullptr, nullptr, wc.hInstance, nullptr);
    REQUIRE(hwnd != nullptr);

    REQUIRE(attachFn(hwnd, 0x101116u, 0x2B64EBu, 0, 30) == 1);

    // Capture composited frame via WM_PRINTCLIENT into an offscreen 32-bit DIB
    HDC capDc = CreateCompatibleDC(nullptr);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = kW;
    bmi.bmiHeader.biHeight = -kH;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* rawBits = nullptr;
    HBITMAP capBmp = CreateDIBSection(capDc, &bmi, DIB_RGB_COLORS, &rawBits, nullptr, 0);
    REQUIRE(capBmp != nullptr);
    REQUIRE(rawBits != nullptr);
    HBITMAP prevBmp = static_cast<HBITMAP>(SelectObject(capDc, capBmp));

    SendMessageW(hwnd, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(capDc), PRF_CLIENT);

    const auto* px = static_cast<const uint8_t*>(rawBits);
    // 1. Verify simulated white text rect (18..90, 24..44) stays crisp bright white on top
    const size_t txtOff = (32u * static_cast<size_t>(kW) + 50u) * 4u;
    REQUIRE(px[txtOff + 2] >= 245u);
    REQUIRE(px[txtOff + 1] >= 240u);
    REQUIRE(px[txtOff + 0] >= 238u);

    // 2. Verify background pixels outside text rect contain glowing AuroraFlow shader (not flat #101116!)
    int glowingPixels = 0;
    for (int y = 60; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            const size_t off = (static_cast<size_t>(y) * static_cast<size_t>(kW) + static_cast<size_t>(x)) * 4u;
            const int db = std::abs(static_cast<int>(px[off + 0]) - 0x16);
            const int dg = std::abs(static_cast<int>(px[off + 1]) - 0x11);
            const int dr = std::abs(static_cast<int>(px[off + 2]) - 0x10);
            if (db + dg + dr >= 12) ++glowingPixels;
        }
    }
    REQUIRE(glowingPixels > 2000);

    detachFn(hwnd);
    SelectObject(capDc, prevBmp);
    DeleteObject(capBmp);
    DeleteDC(capDc);
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    FreeLibrary(dll);
}
#endif
