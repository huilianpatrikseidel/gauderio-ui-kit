# 10 — Gerenciamento de Janelas e Borda Customizada Padrão (`WindowChrome`)

No **Gauderio UI Kit**, a **borda customizada (*Client-Side Decoration / Frameless Chrome*)** é o **padrão oficial** de todas as janelas principais (`Window`) e janelas de diálogo do sistema (`DialogWindow`), garantindo identidade visual 100% coesa em **Windows, macOS e Linux** — sem barras nativas desalinhadas quebrando o *Dark Mode*, *Light Mode* ou *Soft Neumorphic*.

---

## 1. Anatomia da Borda Customizada Padrão (`TitleBar`)

Inspirada diretamente no design sóbrio do **decent sampler editor**, a barra de título (`sizing.titlebar_height = 44 dp`) unifica marca tipográfica em minúsculas, menus, abas de áreas de trabalho com sublinhado de acento e controles minimalistas de janela — **sem ícone de aplicativo** e **sem botões de tema/escala na barra** (que ficam no painel de configurações de cada software):

```text
┌───────────────────────────────────────────────────────────────────────────────────────────────┐
│ decent sampler editor   File  Edit      1. Libraries   2. Sampling   3. Node Map   │  ─  □  × │
│ 1. Marca (Jost, minúsc.) 2. MenuBar             3. WorkspaceSwitcher (Underline)   │  4. Ctrl │
├───────────────────────────────────────────────────────────────────────────────────────────────┤
│                                                                                               │
│                                Área de Conteúdo da Janela                                     │
│                                                                                               │
└───────────────────────────────────────────────────────────────────────────────────────────────┘
```

### Anatomia da Borda Compacta para Janelas de Diálogo (`DialogWindow` e `Dialog` Overlay)

```text
┌──────────────────────────────────────────────────────────┐
│ preferências                                         [×] │
├──────────────────────────────────────────────────────────┤
│                   Conteúdo do Diálogo                    │
├──────────────────────────────────────────────────────────┤
│                                      [Cancelar] [Salvar] │
└──────────────────────────────────────────────────────────┘
```

- **Regra de Consistência:** tanto um `Dialog` intra-janela ([05-widgets-overlays-feedback.md](05-widgets-overlays-feedback.md)) quanto uma `DialogWindow` real do SO compartilham o **mesmo componente `TitleBar`** em modo `CompactDialog`, garantindo aparência idêntica.
- **Sincronização Global de Tema com Fade OKLab:** ao chamar `app.theme().setPreset(preset, /*animate=*/true)`, o `ThemeManager` interpola **todos** os tokens de cor em OKLab ao longo de `250 ms` preservando automaticamente o `custom_accent_` configurado pela aplicação (`setAccentColor` / `clearCustomAccent`), enquanto o `AppWindowShell` sincroniza automaticamente o frame nativo claro/escuro do SO (`Win32WindowChrome::setDarkFrame`).
- **Marca Clicável → `AboutDialog` Padrão:** na `TitleBar` principal, o título da marca em minúsculas (`brandClickable() == true` por padrão) é automaticamente excluído de `isPointInDragRegion`, recebe destaque sutil de hover e emite `onBrandClick`, abrindo o `guik::AboutDialog` na mesma estética da `SplashWindow` (mantendo o botão de configurações na extrema direita com clique direto).

---

## 2. Arquitetura do `WindowManager` e Integração Nativa por SO

Um erro clássico em frameworks com bordas customizadas é perder comportamentos essenciais do sistema operacional (Aero Snap, redimensionamento suave, sombra nativa, maximizar sem cobrir a barra de tarefas). O `WindowManager` evita isso combinando **`SDL_SetWindowHitTest`** com ganchos mínimos de plataforma:

```mermaid
flowchart LR
    Pointer["Evento de Ponteiro (x, y)"] --> HitTest["Window::classifyHitRegion(x, y)"]
    HitTest -->|"Margem 6px (não maximizada)"| Resize["ResizeTop/Bottom/Left/Right/Corners"]
    HitTest -->|"Widget interativo na TitleBar"| Client["Normal (MenuBar, Workspaces, Botões)"]
    HitTest -->|"Área vazia da TitleBar"| Drag["Draggable (Move nativo do SO + Snap)"]
    HitTest -->|"Botão Maximizar (Win11)"| Snap["Suporte a Snap Layouts Win11"]
```

### Comportamento Multiplataforma Garantido

| Recurso | Windows (Win32 + DWM) | macOS (Cocoa / NSWindow) | Linux (Wayland & X11) |
| :--- | :--- | :--- | :--- |
| **Janela Frameless** | `SDL_WINDOW_BORDERLESS` + frame DWM fino (`WS_THICKFRAME`) para preservar recursos nativos | `NSWindowStyleMaskFullSizeContentView` + `titlebarAppearsTransparent` | CSD nativo via `SDL_SetWindowHitTest` + `xdg_toplevel` (Wayland) / `_NET_WM_MOVERESIZE` (X11) |
| **Snap / Maximizar** | **Aero Snap** e `Win+Setas` nativos; **Win11 Snap Layouts** implementado via **Win32 subclass mínimo** (`SetWindowSubclass` interceptando `WM_NCHITTEST` → `HTMAXBUTTON` sobre o botão Maximizar + `WM_NCMOUSEMOVE`/`WM_NCLBUTTONDOWN`, pois `SDL_SetWindowHitTest` não expõe `HTMAXBUTTON`) — *validado na Fase 0* | Fullscreen / Spaces / Tile nativo do macOS | Tiling / Snap nativo do compositor (GNOME, KDE, Hyprland, Sway) |
| **Sombra, Margens e Cantos** | Sombra nativa DWM + cantos arredondados nativos no Windows 11 (zerados ao maximizar) | Sombra e cantos arredondados nativos da Cocoa | **Wayland sem SSD (ex.: GNOME/Mutter):** `Window` reserva **margem externa transparente (`14 dp`)** na superfície para renderizar **sombra projetada SDF client-side** + área invisível de resize (`6 dp`) + borda `1 dp`, colapsando toda a margem e `corner_radius` para `0 dp` ao maximizar, fullscreen ou *tiling WM* |
| **Controles da Janela** | Direita (`─ □ ×`) no estilo do tema `guik` | Configurável: **Traffic Lights nativos à esquerda** (padrão ergonômico macOS) **ou** `WindowControls` customizados do `guik` | Direita (ou esquerda conforme preferência do usuário/tema) |
| **MenuBar** | Integrado no slot 2 da `TitleBar` | Configurável: integrado na `TitleBar` ou espelhado na barra global via bridge `NSMenu` (`guik_platform_extras`, fora do SDL3) | Integrado no slot 2 da `TitleBar` |
| **Multi-Monitor / HiDPI** | Manifesto `PerMonitorV2` obrigatório (Windows 10+) + `SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED` por janela (`100%`–`300%`) | `NSHighResolutionCapable = YES` + `backingScaleFactor` dinâmico (Retina 2x ↔ externo 1x) | `wp_fractional_scale_v1` (Wayland: `1.25x`, `1.5x`, `2.0x`) / escala `Xft.dpi` no X11 |
| **Live Resize (Sem Travar)** | Callback `SDL_AddEventWatch` repinta dentro do loop modal Win32 (`WM_SIZE`/`EXPOSED`) sem borda preta | Redraw síncrono durante live resize da `NSWindow` | Redimensionamento contínuo com recálculo Yoga + SwapChain imediato |

> [!IMPORTANT]
> **Multi-Janela com `sokol_gfx` (Spike da Fase 0) e Modo Plugin (`EmbeddedPlugin`):**
> A criação de múltiplos *swapchains* compartilhando atlases SVG/Fontes em `sokol_gfx` (especialmente contextos GL compartilhados no Linux) é validada obrigatoriamente na **Fase 0** (com fallback para RHI fino próprio atrás de `IRenderer`). Para plugins **CLAP/VST3/AU**, o modo `WindowChromeMode::EmbeddedPlugin` anexa a árvore a uma view filha do host (`HWND`/`NSView*`/`X11 Window`) sem borda customizada (ver [12-threading-audio-bridge-and-platform.md](12-threading-audio-bridge-and-platform.md#32-suporte-arquitetural-a-plugin-hosting-clap--vst3--au)).

### 2.1 Garantias de HiDPI e Redimensionamento em Tempo Real
1. **Janela sempre criada com `SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE`** (exceto diálogos fixos com `resizable = false`).
2. **Escala Independente por Janela:** `Window::effectiveScale()` retorna `os_dpi_scale * theme.effect.user_ui_scale`. Mover uma `DialogWindow` do monitor principal (`150%`) para um monitor secundário (`100%`) atualiza apenas o framebuffer e caches daquela janela sem afetar a janela principal.
3. **Pixel Snapping & Escala Fracionária:** o `Window` entrega ao `SdfRenderer` o `effective_scale` exato; todas as bordas `1 dp`, divisores da `TitleBar`, linhas de grade e posições de glifos sofrem snap para pixels físicos inteiros, evitando qualquer borramento em `125%` / `150%`.
4. **Zoom Global da UI (`user_ui_scale`):** atalhos configuráveis (`Ctrl+`/`Ctrl-`/`Ctrl+0`) ou slider de preferências ajustam `effect.user_ui_scale` (`0.75x..2.0x`) em tempo real, disparando `DirtyFlags::Layout | DirtyFlags::Paint` em todas as janelas abertas.
5. **Restrições Responsivas:** `min_size` e `max_size` são especificados em `LogicalPx` (`dp`) e convertidos automaticamente para o espaço do SO conforme o DPI do monitor atual.

---

## 3. Especificação dos Componentes de Janela

### 3.1 `Window` (`MainWindow`)
- **Herança:** Raiz de uma árvore `Widget` (gerenciada pelo `WindowManager`, com contexto `sokol_gfx` / `SwapChain` próprio e `OverlayManager` dedicado)
- **Renderização SDF:** Contorno externo de 1 px (`color.window.border_active` / `border_inactive`) quando em estado `Restored` (removido em `Maximized` / `Fullscreen`) + composição `TitleBar` fixa no topo + slot de conteúdo principal Flexbox + barra de status inferior opcional.

#### Estados
| Estado | Gatilho | Comportamento Visual |
| :--- | :--- | :--- |
| `ActiveFocused` | Janela possui foco do SO | `TitleBar` em `color.window.titlebar_bg`, borda `color.window.border_active` |
| `InactiveUnfocused` | Usuário focou outro app/janela | Atenua suavemente para `color.window.titlebar_bg_inactive`, `color.window.border_inactive` e textos/ícones secundários |
| `Restored` | Janela flutuante normal | Margem de hit-test de redimensionamento (`6 px`) ativa; cantos arredondados |
| `Maximized` | Botão Maximizar / duplo clique na barra / Snap | Zera `corner_radius`, desativa borda externa de 1 px, troca ícone Maximizar → Restaurar |
| `Fullscreen` | `F11` / modo tela cheia | Opcionalmente oculta `TitleBar` (revelando ao encostar o mouse no topo) |
| `Minimized` | Botão Minimizar | Suspende totalmente renderização e ticks de animação (`< 0.1%` CPU / `0` frames) |
| `DirtyUnsaved` | `document_dirty == true` | Exibe indicador `color.window.dirty_indicator` (`•`) ao lado do título e aciona guarda de fechamento |

#### Eventos
| Evento | Assinatura C++20 | Quando Dispara |
| :--- | :--- | :--- |
| `onBeforeClose` | `Signal<CloseReason, bool& allow_close>` | Clique em `×`, `Alt+F4`/`Cmd+Q` ou menu do SO (permite abrir `Dialog` "Salvar alterações?") |
| `onFocusChanged` | `Signal<bool focused>` | Ganho ou perda de foco do SO |
| `onWindowStateChanged` | `Signal<WindowDisplayState>` | Transições `Restored` / `Maximized` / `Minimized` / `Fullscreen` |
| `onDpiScaleChanged` | `Signal<float new_scale>` | Janela arrastada para monitor com escala diferente |
| `onMove` / `onResize` | `Signal<RectI bounds>` | Mudança de posição/tamanho (para persistência) |
| `onGlobalFileDrop` | `Signal<std::span<const std::string>>` | Arquivos soltos em qualquer área sem handler específico |

#### Propriedades de Personalização
| Propriedade | Tipo C++20 | Padrão | Descrição |
| :--- | :--- | :--- | :--- |
| `app_name` / `document_title` | `std::string` | `""` | Nome do software e subtítulo opcional do projeto aberto |
| `app_icon_svg` | `std::string` | `""` | Ícone SVG vetorial exibido na `TitleBar` (e exportado para ícone da barra de tarefas via ThorVG) |
| `document_dirty` | `bool` | `false` | Indica alterações não salvas (`•`) |
| `chrome_mode` | `WindowChromeMode` | `CustomStandard` | `CustomStandard` (padrão), `CustomCompactDialog`, `CustomMinimal`, `FramelessNoChrome` (usado por `SplashWindow`), `NativeOS`, `EmbeddedPlugin` (CLAP/VST3/AU) |
| `resizable` / `minimizable` / `maximizable` | `bool` | `true` | Capacidades permitidas nos controles e hit-test |
| `always_on_top` | `bool` | `false` | Mantém janela acima das demais |
| `min_size` / `max_size` / `initial_size` | `Vec2I` | `{640, 400}` / `{0, 0}` / `{1280, 720}` | Restrições de geometria em `LogicalPx` |
| `persist_geometry_key` | `std::string` | `""` | Chave para salvar/restaurar posição, tamanho e estado maximizado (com proteção contra monitor desconectado) |
| `titlebar` | `WeakRef<TitleBar>` *(propriedade interna de `Window`)* | Criada automaticamente | Acesso seguro aos slots da barra customizada |
| `content` / `status_bar` | `WidgetPtr` | `nullptr` | Conteúdo principal e barra de status opcional no rodapé |

#### Design Tokens Consumidos
`color.bg.canvas`, `color.window.titlebar_bg`, `color.window.titlebar_bg_inactive`, `color.window.border_active`, `color.window.border_inactive`, `color.window.dirty_indicator`, `sizing.titlebar_height`, `sizing.window_resize_border`, `radius.md`, `border.width_thin`, `motion.duration_fast`.

---

### 3.2 `TitleBar` (`WindowChrome`)
- **Herança:** `Control -> Widget`
- **Renderização SDF:** Barra horizontal limpa e sóbria (`sizing.titlebar_height = 44 dp`, ou `36 dp` em diálogos) com divisor inferior sutil de `1 dp` (`color.border.subtle`). Qualquer espaço não ocupado por widgets interativos é automaticamente registrado como `HitRegion::Draggable`.

#### Estrutura de Slots da `TitleBar`
1. **Slot 1 — `brand_slot` (Esquerda):** Nome tipográfico do aplicativo em **minúsculas** (`Jost` semibold/bold na `color.accent.primary`, sem ícone de aplicativo por padrão) + ponto opcional `dirty_indicator` (`•`).
2. **Slot 2 — `menu_slot` (Logo após a marca):** `MenuBar` embutido horizontalmente (*File, Edit, View...*) — colapsa automaticamente para botão hambúrguer `☰` (`DropdownMenu`) em janelas estreitas.
3. **Slot 3 — `workspace_slot` (Centralizado):** `WorkspaceSwitcher` com abas planas limpas (`UnderlineCompact` como padrão, ex.: `1. Libraries   2. Sampling   3. Node Map   4. UI Designer   5. Code Editor`) destacadas por linha inferior de `2 dp` na cor de acento.
4. **Slot 4 — `controls_slot` (Direita — ou Esquerda no modo macOS nativo):** `WindowControls` minimalistas (`─  □  ×`) sem botões de tema nem escala (configurações de tema/escala ficam no painel de configurações de cada aplicativo).

#### Estados
| Estado | Gatilho | Comportamento Visual |
| :--- | :--- | :--- |
| `WindowActive` | Janela com foco | Fundo `color.window.titlebar_bg`, marca em `color.accent.primary`, texto `color.text.primary` |
| `WindowInactive` | Janela sem foco | Fundo `color.window.titlebar_bg_inactive`, texto e controles atenuados para `color.text.muted` |
| `CompactOverflow` | Largura da janela menor que soma dos slots | Recolhe `MenuBar` em botão `☰` preservando workspaces e controles |
| `DraggingWindow` | Arrasto nativo iniciado | Mantém feedback limpo sem disparar cliques acidentais |

#### Eventos
| Evento | Assinatura C++20 | Quando Dispara |
| :--- | :--- | :--- |
| `onBrandClick` | `Signal<>` | Clique no título da marca em minúsculas (`brandRect()`, excluído automaticamente de `isPointInDragRegion` quando `brandClickable() == true`); conectado pelo `AppWindowShell` para abrir `AboutDialog` |
| `onMenuClick` / `onMenuHover` | `Signal<size_t, std::string_view>` | Clique ou hover nos rótulos de menu da `TitleBar` (`File`, `Edit`, `View`) |
| `onDoubleClickDragArea` | `Signal<>` | Duplo clique em região arrastável (padrão: alterna Maximizar/Restaurar) |
| `onActionClick` | `Signal<std::string_view action_id>` | Clique em um botão de ação adicionável via `addTrailingAction(id, icon, tooltip)` (ex.: engrenagem de Configurações, excluído automaticamente de `isPointInDragRegion`) |

#### `guik::AppWindowShell` & Integração de Plataforma (`guik_widgets_std` + `guik_platform_extras`)
Para evitar que cada aplicação reimplemente código de janela, menus da barra de título, modal "Sobre" ou progresso de barra de tarefas, o framework fornece o controlador de alto nível **`guik::AppWindowShell`** (`include/guik/widgets/overlays/app_window_shell.hpp`):
- **Attach/Detach Automático de Chrome Nativo:** anexa `Win32WindowChrome::attach(win)` ao construir (quando `!headless`) e desanexa com segurança no destrutor via `WeakRef<Widget>`.
- **Sincronização Automática de Frame Claro/Escuro:** escuta `app.theme().onThemeChanged` e chama `Win32WindowChrome::setDarkFrame` apenas quando `tokens.is_dark` alterna durante o fade.
- **Menus da `TitleBar` com Troca Automática por Hover (`setMenus`):** gerencia o `DropdownMenu` ancorado com abertura/fechamento animados, alternância contínua ao passar o mouse entre `File ↔ Edit ↔ View` (via `ExpandableMenu::onOutsideMove` + `TitleBar::hitMenuIndex`), e abertura direta do `AboutDialog` caso o usuário clique na marca com um menu aberto.
- **`AboutDialog` Embutido (`setAboutInfo` / `openAbout`):** exibe a tela "Sobre" na estética da `SplashWindow` (shader GPU procedural + faixa fosca inferior) ao clicar no título da marca.
- **Ação de Configurações (`setSettingsAction`):** registra ou atualiza o tooltip do botão de engrenagem na `TitleBar` sem duplicar ícones em trocas de idioma.
- **Progresso na Barra de Tarefas (`setTaskbarProgress`):** encapsula `Win32WindowChrome::setTaskbarProgress` com instância `ITaskbarList3` em cache (zero boilerplate COM nas aplicações).
- **Drop Global de Arquivos (`Window::onFilesDropped`):** `ApplicationContext` emite automaticamente `Window::onFilesDropped` para qualquer arquivo/pasta solto sobre a janela sem consumidor específico, eliminando a necessidade de widgets interceptadores manuais.
- **Detecção de Tema do SO (`Win32WindowChrome::systemPrefersDark()`):** consulta `AppsUseLightTheme` no Windows (com fallback multiplataforma) para apps com opção `"Sistema"`.
- **`guik::FileDialogs` (`include/guik/platform/file_dialogs.hpp`):** diálogos nativos assíncronos multiplataforma (`openFolder`, `openFiles`) construídos sobre `SDL_ShowOpenFolderDialog` / `SDL_ShowOpenFileDialog` com marshaling automático do callback para a UI thread via `ApplicationContext::post(...)`.

#### Propriedades de Personalização
| Propriedade | Tipo C++20 | Padrão | Descrição |
| :--- | :--- | :--- | :--- |
| `height` | `float` | `sizing.titlebar_height` | Altura da barra (`44 dp` janela principal / `36 dp` diálogo) |
| `brand_visible` | `bool` | `true` | Exibe nome da aplicação |
| `show_app_icon` | `bool` | `false` | **Sem ícone por padrão** (opt-in caso um app queira exibir) |
| `app_name_lowercase` | `bool` | `true` | Renderiza nome da aplicação em minúsculas na fonte `Jost` |
| `menu_bar` | `WidgetPtr` (`std::unique_ptr<MenuBar>`) | `nullptr` | Menu integrado no slot 2 (acessível via `WeakRef<MenuBar>`) |
| `workspace_switcher` | `WidgetPtr` (`std::unique_ptr<WorkspaceSwitcher>`) | `nullptr` | Seletor de áreas de trabalho no slot 3 |
| `workspace_alignment` | `HorizontalAlign` | `Center` | `Start`, `Center` (padrão) ou `End` |
| `utility_widgets` | `std::vector<WidgetPtr>` | `{}` | Slot vazio por padrão (tema e escala ficam nas Configurações do app) |
| `show_bottom_divider` | `bool` | `true` | Linha divisória de `1 dp` separando a barra do conteúdo |
| `glass_effect` | `bool` | `false` | Permite aplicar `Dual Kawase Blur` sutil se conteúdo rolar por trás |

#### Design Tokens Consumidos
`color.window.titlebar_bg`, `color.window.titlebar_bg_inactive`, `color.window.dirty_indicator`, `color.border.subtle`, `color.text.primary`, `color.text.secondary`, `color.text.muted`, `sizing.titlebar_height`, `sizing.titlebar_dialog_height`, `sizing.icon_sm`, `spacing.xs`, `spacing.sm`, `typography.size_sm`, `typography.weight_semibold`, `motion.duration_fast`.

---

### 3.3 `WorkspaceSwitcher` (Área de Áreas de Trabalho na `TitleBar`)
- **Herança:** `Control -> Widget` (variação especializada de `SegmentedButton` / `TabBar` otimizada para a altura compacta da `TitleBar`, sempre registrada como `HitRegion::Normal` para cliques imediatos)
- **Renderização SDF:** Pílula ou abas compactas (`SdfRoundedBox`) com indicador ativo deslizante animado via `motion.spring_snappy`; suporta tanto **áreas de trabalho fixas** (modos do editor) quanto **abas dinâmicas** (documentos/projetos) com botão `+`, fechar (`×`), reordenação por arrasto e overflow automático.

#### Estados
| Estado | Gatilho | Comportamento Visual |
| :--- | :--- | :--- |
| `WorkspaceNormal` | Área inativa | Texto `color.text.secondary`, fundo transparente |
| `WorkspaceHovered` | Mouse sobre área | Fundo `color.bg.surface_hover`, texto `color.text.primary` |
| `WorkspaceActive` | Área de trabalho atual | **Fundo transparente** (sem caixa/pílula), texto `color.text.primary` (`weight_medium`) marcado **exclusivamente** pela linha inferior de `2 dp` em `color.accent.primary` |
| `WorkspaceDirty` | Alterações não salvas naquela área/documento | Ponto `color.window.dirty_indicator` |
| `WorkspaceDragging` | `reorderable == true` | Arrasto horizontal com reordenação fluida |
| `WindowInactive` | Janela sem foco | Atenua destaque mantendo legibilidade |

#### Eventos
| Evento | Assinatura C++20 | Quando Dispara |
| :--- | :--- | :--- |
| `onSelectionChanged` | `Signal<std::string_view new_id, std::string_view old_id>` | Clique ou atalho (`Ctrl+1..9` / `Ctrl+Tab`) |
| `onWorkspaceAddRequested` | `Signal<>` | Clique no botão opcional `+` |
| `onBeforeClose` | `Signal<std::string_view id, bool& allow>` | Clique em `×` (em modo de abas dinâmicas) |
| `onWorkspaceReordered` | `Signal<size_t from, size_t to>` | Após reordenação via drag |
| `onWorkspaceContextMenu` | `Signal<std::string_view id, Vec2F pos>` | Botão direito (Duplicar, Renomear, Resetar Layout, Fechar) |

#### Propriedades de Personalização
| Propriedade | Tipo C++20 | Padrão | Descrição |
| :--- | :--- | :--- | :--- |
| `workspaces` | `std::vector<WorkspaceItem>` | `{}` | `id`, `label`, `icon_svg`, `badge_count`, `dirty`, `closable`, `disabled`, `shortcut` |
| `active_id` | `std::string` | `""` | Área de trabalho selecionada |
| `setWorkspaceDirty(id, dirty)` | método | `false` | Marca uma área de trabalho com ponto de atividade (`color.accent.primary`) |
| `TitleBar::menuItemRect(idx)` + `DropdownMenu::openAt(...)` | integração | — | Ancora menus suspensos (`Arquivo`, `Editar`, `Visualizar`) diretamente abaixo do rótulo da `TitleBar`, com suporte a separadores, atalhos monoespaçados, clique-fora e `Esc` |
| `visual_style` | `WorkspaceStyle` | `UnderlineCompact` | `UnderlineCompact` (abas planas com linha inferior de `2 dp` na cor de acento — padrão sóbrio), `AttachedTabs` (abas conectadas ao painel com linha superior de acento) ou `SegmentedPill` |
| `allow_add` / `reorderable` | `bool` | `false` / `false` | Habilita criação e reordenação dinâmica |
| `enable_number_shortcuts` | `bool` | `true` | Mapeia `Ctrl+1..9` (`Cmd+1..9` no macOS) para troca instantânea |

#### Design Tokens Consumidos
`color.bg.surface`, `color.bg.surface_subtle`, `color.bg.surface_hover`, `color.bg.surface_selected`, `color.accent.primary`, `color.border.subtle`, `color.border.focus`, `color.text.primary`, `color.text.secondary`, `color.window.dirty_indicator`, `radius.sm`, `radius.pill`, `spacing.xs`, `spacing.sm`, `sizing.icon_xs`, `typography.size_sm`, `typography.weight_medium`, `motion.spring_snappy`.

---

### 3.4 `WindowControls` (Botões de Gerenciamento da Janela)
- **Herança:** `Control -> Widget`
- **Renderização SDF:** Conjunto de botões vetoriais SVG (Minimizar `─`, Maximizar `□` / Restaurar `❐`, Fechar `×` e opcionalmente Fixar no Topo `pin`), desenhados com precisão subpixel em qualquer DPI.

#### Estados
| Estado | Gatilho | Comportamento Visual |
| :--- | :--- | :--- |
| `Normal` | Padrão | Fundo transparente, ícones em `color.text.secondary` |
| `ControlHovered` | Mouse sobre Min / Max / Pin | Fundo `color.window.control_hover`, ícone `color.text.primary` |
| `ControlPressed` | Clique em Min / Max / Pin | Fundo `color.window.control_active` |
| `CloseHovered` | Mouse sobre Fechar (`×`) | Fundo vermelho `color.window.close_hover`, ícone `color.text.inverse` |
| `ClosePressed` | Clique em Fechar (`×`) | Fundo `color.window.close_active`, ícone `color.text.inverse` |
| `PinActive` | `always_on_top == true` | Ícone Pin aceso em `color.accent.primary` |
| `WindowInactive` | Janela sem foco | Ícones atenuados em `color.text.muted` |
| `Disabled` | Ex.: `maximizable == false` | Botão oculto ou desabilitado conforme `disabled_behavior` |

#### Eventos
| Evento | Assinatura C++20 | Quando Dispara |
| :--- | :--- | :--- |
| `onMinimizeClick` | `Signal<>` | Minimiza a janela |
| `onMaximizeRestoreClick` | `Signal<>` | Alterna Maximizado ↔ Restaurado |
| `onCloseClick` | `Signal<>` | Dispara fluxo `Window::onBeforeClose` |
| `onPinChanged` | `Signal<bool pinned>` | Alterna `always_on_top` |

#### Propriedades de Personalização
| Propriedade | Tipo C++20 | Padrão | Descrição |
| :--- | :--- | :--- | :--- |
| `layout_style` | `WindowControlsStyle` | `PlatformAdaptive` | `UnifiedRight` (igual em todos SOs à direita), `PlatformAdaptive` (direita Win/Linux, esquerda macOS), `MacNativeTrafficLights` (usa botões nativos da Cocoa no macOS) |
| `show_minimize` / `show_maximize` / `show_close` | `bool` | `true` / `true` / `true` | Visibilidade individual (em diálogos normalmente apenas `show_close = true`) |
| `show_pin_button` | `bool` | `false` | Botão opcional "Sempre no Topo" (útil em ferramentas flutuantes de áudio!) |
| `button_width` | `float` | `sizing.window_control_width` | Largura de cada botão (`44 px` padrão) |

#### Design Tokens Consumidos
`color.window.control_hover`, `color.window.control_active`, `color.window.close_hover`, `color.window.close_active`, `color.accent.primary`, `color.text.primary`, `color.text.secondary`, `color.text.muted`, `color.text.inverse`, `sizing.window_control_width`, `sizing.icon_xs`, `sizing.icon_sm`, `motion.duration_fast`.

---

### 3.5 `DialogWindow` (Janela de Diálogo OS-Level com Borda Customizada)
- **Herança:** `Window` (janela real do sistema operacional vinculada opcionalmente via `WeakRef<Window>`)
- **Renderização SDF:** Utiliza exatamente a mesma **borda customizada padrão** em modo `CustomCompactDialog` (`sizing.titlebar_dialog_height = 32 px`, ícone + título + botão `×` customizado, sem `MenuBar` nem `WorkspaceSwitcher`), herdando 100% dos tokens de tema em tempo real e podendo ser arrastada livremente inclusive para fora da janela principal ou para um **segundo monitor**.

#### Quando Usar `DialogWindow` (OS-Level) vs. `Dialog` (Overlay Intra-Janela)
| Critério | `Dialog` (Overlay em [05](05-widgets-overlays-feedback.md)) | `DialogWindow` (Janela OS em `10`) |
| :--- | :--- | :--- |
| **Exemplos típicos** | Confirmação rápida ("Excluir tag EXIF?"), alertas curtos, formulários rápidos | Preferências do app, Exportação avançada, Sobre, Inspetor/Mixer destacável em 2º monitor |
| **Pode sair da janela principal / ir para 2º monitor?** | Não (vive dentro da viewport da janela pai) | **Sim** (janela real do SO) |
| **Backdrop Blur sobre a janela pai** | Sim (Dual Kawase `CaptureOnOpen`) | Não necessário (sombra nativa do SO + bloqueio modal opcional na janela pai) |
| **Borda / Visual** | Mesma `TitleBar` compacta + `ThemeTokens` | Mesma `TitleBar` compacta + `ThemeTokens` |

#### Estados
Herda `Window` (`ActiveFocused`, `InactiveUnfocused`, `Restored`) + `ModalBlockingParent` (se `modality == ParentModal`, pisca suavemente a borda ao clicar na janela pai bloqueada, igual padrão desktop!).

#### Eventos
Herda `Window` (`onBeforeClose`, `onFocusChanged`) + `onResult(DialogResult result)` (`Confirmed`, `Cancelled`, `Custom(id)`).

#### Propriedades de Personalização
| Propriedade | Tipo C++20 | Padrão | Descrição |
| :--- | :--- | :--- | :--- |
| `parent` | `WeakRef<Window>` | `{}` | Janela dona (centraliza automaticamente sobre ela e mantém acima na pilha Z) |
| `modality` | `WindowModality` | `ParentModal` | `NonModal` (tool window flutuante), `ParentModal` (bloqueia só a janela pai), `ApplicationModal` |
| `title` / `icon_svg` | `std::string` | `""` | Cabeçalho na borda customizada compacta |
| `resizable` | `bool` | `false` | Diálogos simples fixos; preferências/inspetores podem ser redimensionáveis |
| `close_on_escape` | `bool` | `true` | `Esc` fecha/cancela automaticamente |
| `content` / `footer_actions` | `WidgetPtr` / `std::vector<DialogAction>` | `nullptr` / `{}` | Corpo e rodapé padronizado |

#### Design Tokens Consumidos
Todos os tokens de `Window` + `TitleBar` (`sizing.titlebar_dialog_height`, `color.window.titlebar_bg`, `color.window.border_active`, `color.window.close_hover`) + tokens de `Dialog` (`color.bg.surface_elevated`, `color.border.subtle`, `spacing.md`, `spacing.lg`, `radius.md`).

---

### 3.6 `SplashWindow` (Tela de Carregamento SDF com Shapes Animados por Shader) `[P1 — Sampler / Opcional]`
- **Herança:** `Window` (`chrome_mode = WindowChromeMode::FramelessNoChrome`, janela centralizada no monitor ativo com `SDL_WINDOW_TRANSPARENT | SDL_WINDOW_BORDERLESS`, sem `TitleBar` nem `WindowControls`, `resizable = false`, `always_on_top = true`)
- **Propósito:** Componente pronto e opcional para aplicativos com inicialização de módulos/bibliotecas (ex.: **Decent Sampler Editor**). Visual limpo **100% SDF arredondado** (`radius.lg`, sem carregamento externo de SVG nem arquivos Lottie), com fundo transparente, blur mascarado, contorno `color.border.accent_subtle`, bloco tipográfico posicionado na base (nome em minúsculas `Jost`, subtítulo e versão limpa sem caixa em `Space Mono`), **shapes orgânicos animados proceduralmente via shader GPU conforme a `AccentColor` ativa**, `ProgressBar` e label de carregamento de cada módulo (atualizável via `postProgress()` thread-safe).

#### Shapes Animados Procedurais por `AccentColor` (`shaders/sdf_splash_bg.glsl`)
Em vez de embutir arquivos Lottie estáticos no framework, o fundo animado é gerado em tempo real por **um único fragment shader GPU procedural** (`< 2 KB` compilado via `sokol-shdc`, **1 draw call**, resolução infinita em qualquer DPI, teto de **30 FPS** e congelado automaticamente em um *hero frame* limpo quando `motion.reduced_motion == true`):
- **Adaptação dinâmica a qualquer `AccentColor` (OKLCH):** o shader recebe a `AccentColor` atual convertida em OKLCH, deriva automaticamente 2 cores harmônicas/análogas ajustadas para a luminosidade do tema (`Dark Studio` vs. `Light Daylight`) e seleciona uma **família geométrica distinta conforme o setor de matiz (Hue)** quando `backdrop_pattern == AutoByAccentHue`:

| Faixa de Matiz OKLCH (`AccentColor`) | Exemplos de Cor | Padrão Procedural (`SplashBackdropPattern`) | Visual Animado |
| :--- | :--- | :--- | :--- |
| **`36° – 75°`** | Laranja (`#F26B1D`), Terracota | `SilkRibbons` | Fitas fluidas translúcidas com cristas especulares suaves |
| **`215° – 275°`** | Azul (`#2254D8`), Índigo, Ciano | `AuroraFlow` | Cortinas verticais luminosas com linhas de contorno harmônicas |
| **`120° – 215°`** | Verde, Esmeralda, Teal | `HarmonicWaves` | Ondas senoidais entrelaçadas em camadas com fase lenta |
| **`275° – 335°`** | Violeta, Roxo, Magenta | `NebulaContours` | Curvas topográficas orgânicas com gradiente difuso |
| **`335° – 36°`** | Vermelho (`#D12F2F`), Carmesim, Coral | `AcousticRings` | Arcos concêntricos respirando suavemente a partir da borda direita |
| **`75° – 120°`** | Ouro (`#EAB308`), Âmbar, Mostarda | `SolarCaustics` | Cáusticas refrativas sutis em movimento lento |

- O app também pode fixar explicitamente qualquer um dos 6 padrões ou desligar com `SplashBackdropPattern::None` (usando apenas o vidro fosco).

#### Estratégia de Transparência e Blur Mascarado (Multiplataforma)
- **Fundo Transparente + Máscara SDF:** framebuffer `RGBA8` com cantos arredondados perfeitos (`SdfRoundedBox`, `radius.lg`) e recorte limpo sobre o desktop.
- **Modos de Blur (`SplashBlurMode`):**
  1. `OsDesktopBackdrop` *(blur do desktop real atrás da janela transparente arredondada)*: usa `DWM` / *DirectComposition* no Windows 10/11, `NSVisualEffectView` no macOS e blur do compositor no Linux/Wayland — com **fallback automático para `color.bg.glass_fallback`** quando indisponível ou quando `effect.blur_quality == Off`.
  2. `None`: superfície fosca semitransparente/sólida sem blur de sistema.

#### Exemplo de Uso em Código (API Enxuta)
```cpp
auto splash = app.windows().createSplash({
    .app_name         = "decent sampler editor",
    .subtitle         = "instrument authoring studio",
    .version_text     = "v2.0.0",
    .transparent_bg   = true,
    .blur_mode        = guik::SplashBlurMode::OsDesktopBackdrop,
    .backdrop_pattern = guik::SplashBackdropPattern::AutoByAccentHue, // muda forma + paleta pela AccentColor!
    .size             = {548, 304},
    .show_delay_ms    = 0.0f // 0 = exibe imediatamente; >0 = só aparece se boot demorar
});

// Seguro para chamar da Main Thread ou de qualquer worker do TaskPool:
splash->postProgress(0.25f, "Carregando fontes e temas...", "core_init");
splash->postProgress(0.62f, "Carregando bibliotecas de samples (42/68)...", "sample_library_index");
splash->postProgress(0.92f, "Restaurando workspace...", "workspace_restore");
splash->finishAndClose(/*fade_out=*/true); // Fade-out suave + exibe MainWindow
```

#### Estados
| Estado | Gatilho | Comportamento Visual |
| :--- | :--- | :--- |
| `DelayPending` | `show_delay_ms > 0` e boot ainda rápido | Oculta; se `finishAndClose()` ocorrer antes, nem pisca na tela |
| `Opening` | Início da exibição | Fade-in rápido (`motion.duration_fast`) |
| `Loading` | Progresso em curso (`0.0..1.0` ou indeterminado) | Shader procedural animado a 30 FPS (ou estático em `reduced_motion`) + `ProgressBar` suave + label do módulo (`Jost`) + percentual e tag de módulo (`Space Mono`) |
| `Error` | Falha crítica no boot (`setError(msg)`) | Barra em `color.status.danger`, mensagem detalhada e botão fechar |
| `Closing` | `finishAndClose()` chamado | Fade-out suave (`motion.duration_normal`) coordenado com a abertura da `MainWindow` |

#### Eventos
| Evento | Assinatura C++20 | Quando Dispara |
| :--- | :--- | :--- |
| `onShown` | `Signal<>` | Quando a splash efetivamente fica visível |
| `onFinished` | `Signal<>` | Ao concluir o fade-out e fechar a janela |
| `onCancelRequested` | `Signal<>` | Se `allow_cancel == true` e usuário pressionar `Esc` |

#### Propriedades de Personalização
| Propriedade | Tipo C++20 | Padrão | Descrição |
| :--- | :--- | :--- | :--- |
| `app_name` / `subtitle` / `version_text` | `std::string` | `""` | Nome em minúsculas (`Jost`), subtítulo e versão tipográfica limpa sem caixa (`Space Mono`), ancorados na parte inferior acima da faixa de progresso |
| `backdrop_pattern` | `SplashBackdropPattern` | `AutoByAccentHue` | `AutoByAccentHue`, `SilkRibbons`, `AuroraFlow`, `HarmonicWaves`, `NebulaContours`, `AcousticRings`, `SolarCaustics` ou `None` |
| `backdrop_motion_speed` | `float` | `1.0f` | Multiplicador de velocidade da animação procedural (ignorado se `motion.reduced_motion == true`) |
| `transparent_bg` | `bool` | `true` | Ativa fundo transparente real (`SDL_WINDOW_TRANSPARENT`) fora da máscara SDF `radius.lg` |
| `blur_mode` | `SplashBlurMode` | `OsDesktopBackdrop` | `None` ou `OsDesktopBackdrop` (com fallback automático para `color.bg.glass_fallback`) |
| `size` | `Vec2I` | `{548, 304}` | Dimensão lógica (`LogicalPx`) |
| `show_progress_bar` / `show_percentage` | `bool` | `true` / `true` | Exibe `ProgressBar` e percentual tabular |
| `indeterminate` | `bool` | `false` | Modo indeterminado quando o total de etapas é desconhecido |
| `status_text` / `module_tag` / `progress` | `std::string` / `float` | `""` / `0.0f` | Texto de etapa, rótulo do módulo e progresso `[0.0..1.0]` via `postProgress()` thread-safe |
| `show_delay_ms` / `min_display_ms` | `float` | `0.0f` / `0.0f` | Controle de atraso e tempo mínimo em tela |
| `allow_cancel` | `bool` | `false` | Permite cancelar inicialização com `Esc` |

#### Design Tokens Consumidos
`color.bg.surface`, `color.bg.glass_tint`, `color.bg.glass_fallback`, `color.border.accent_subtle`, `color.accent.primary`, `color.status.danger`, `color.text.primary`, `color.text.secondary`, `color.text.muted`, `typography.font_ui` (`Jost`), `typography.font_mono` (`Space Mono`), `typography.tabular_nums`, `radius.lg`, `radius.pill`, `spacing.md`, `spacing.lg`, `elevation.lg`, `effect.blur_quality`, `effect.backdrop_blur_md`, `motion.duration_fast`, `motion.duration_normal`, `motion.reduced_motion`, `motion.decorative_fps_cap`.
