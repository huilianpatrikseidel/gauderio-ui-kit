# 02 — Sistema de Design Tokens, Contraste WCAG, Accent Color e Temas Dinâmicos

O **Gauderio UI Kit** separa 100% do visual da lógica dos widgets através de um contrato único de **Design Tokens** (`guik::ThemeTokens`).

- **Zero lookup de strings em tempo de renderização:** tokens são armazenados em structs C++20 fortemente tipadas com acesso `O(1)`.
- **Troca em tempo real:** qualquer aplicativo pode alternar entre **Dark Studio**, **Light Daylight**, **Soft Neumorphic**, **High Contrast** (Dark/Light, sincronizado com o SO) ou aplicar **Accent Color** e overrides globais em tempo real sem reiniciar a aplicação, com transição interpolada opcional em espaço **OKLab**.
- **Espaço de Cores Canônico (Decisão Única):**
  - **API C++20 e Tokens (`guik::Color`):** sempre em **sRGB normalizado `[0.0..1.0]`** (ou `RGBA8` via `fromHex`) — intuitivo para designers, JSON e CSS/Hex.
  - **Renderização GPU (`SdfRenderer`):** conversão determinística `sRGB → Linear RGB` no upload/shader, com *premultiplied alpha blending* e antialiasing SDF em espaço linear (evitando halos escuros em bordas e texto) e conversão `Linear → sRGB` na saída do swapchain.
  - **Interpolação de Temas e Derivação de Accent Color:** espaço perceptual **OKLab / OKLCH** (mantém luminosidade e saturação uniformes ao transicionar temas ou gerar `hover`/`active`/`subtle`).

---

## 1. Tipos Base de Tokens em C++20

```cpp
namespace guik {

// Sempre sRGB [0..1] na fronteira da API e dos Design Tokens.
// Shaders convertem para Linear RGB; ThemeManager converte para OKLab/OKLCH.
struct Color {
    float r{0.f}, g{0.f}, b{0.f}, a{1.f};
    static constexpr Color fromHex(uint32_t rgba) noexcept;
    constexpr Color withAlpha(float alpha) const noexcept;
    static float relativeLuminance(Color c) noexcept;          // WCAG 2.1
    static float contrastRatio(Color fg, Color bg) noexcept;   // WCAG 2.1 [1.0..21.0]
    static Color pickContrastingInk(Color bg) noexcept;        // Garante >= 4.5:1
};

struct SdfShadowToken {
    float offset_x{0.f};
    float offset_y{0.f};
    float blur{0.f};      // Raio de suavização analítica SDF (LogicalPx)
    float spread{0.f};
    Color color{};
};

struct CubicBezier {
    float x1, y1, x2, y2;
};

struct SpringConfig {
    float stiffness{324.f}; // k
    float damping{36.f};    // c — para criticamente amortecida (zeta = 1.0): c = 2 * sqrt(k * mass)
    float mass{1.f};
};

enum class BlurQuality : uint8_t {
    Off,        // Desliga Kawase Backdrop Blur e usa color.bg.glass_fallback
    FastKawase, // 2 passes em 1/4 res (padrão seguro em GPUs integradas)
    HighKawase  // 3 passes em 1/4 res (suavidade máxima)
};

} // namespace guik
```

---

## 2. Sistema de Accent Color e Derivação Automática em OKLCH

A **Accent Color** é um cidadão de primeira classe no framework (suportando cor da marca do aplicativo, escolha livre do usuário ou sincronização com a cor de destaque do SO — Windows DWM, macOS `NSColor.controlAccentColor`, Linux XDG Desktop Portal).

Alterar apenas `accent.primary` manualmente dessincronizaria `hover`, `active`, `subtle`, `on_primary` e `border.focus`. Por isso, `ThemeManager::setAccentColor(Color base_seed)` executa **`deriveAccentPalette(base_seed, theme_polarity)`** em espaço **OKLCH**:

| Token Derivado | Regra Determinística em OKLCH | Garantia |
| :--- | :--- | :--- |
| `color.accent.primary` | Ajusta luminosidade `L` da cor semente mantendo matiz `H` e croma `C` para satisfazer `contrast(primary, surface) >= 3.0:1` | Visível em bordas/ícones/controles |
| `color.accent.on_primary` | `pickContrastingInk(primary)` — escolhe `#FFFFFF` ou `#0B0E14` pela maior razão WCAG | Sempre **`>= 4.5:1`** (AA) / `>= 7.0:1` (AAA no High Contrast) |
| `color.accent.primary_hover` | Dark: `L - 0.06` (ou `+0.06` se `on_primary` for escuro); Light: `L - 0.06` | Sempre mantém `contrast(on_primary, hover) >= 4.5:1` |
| `color.accent.primary_active` | Dark/Light: `L - 0.12` | Feedback tátil nítido e acessível |
| `color.accent.primary_subtle` | Mesmo `H`, `C * 0.65`, alpha `0.18` (Dark) / `0.12` (Light) | Fundo suave para seleções e hover sem comprometer `text.primary` |
| `color.border.focus` | Mesmo `H`, `L` elevado em Dark / aprofundado em Light | Sempre **`>= 3.5:1`** contra `canvas` e `surface` |
| `color.border.accent` | Espelha `accent.primary` (100%) | Contorno de destaque para cards ativos/selecionados ou modo `AccentSolid` |
| `color.border.accent_subtle` | Mesmo `H`, `C * 0.85`, alpha `0.60` (Dark) / `0.45` (Light) | Contorno sóbrio em Accent Color para cards/painéis sem competir com controles internos |
| `color.bg.surface_selected` | Mistura perceptual `mix_oklab(surface, primary, 0.18)` | Mantém `text.primary` acima de `7:1` |
| `color.window.dirty_indicator` | Espelha `accent.primary` (ou alta visibilidade no High Contrast) | Coerência na `TitleBar` |

```cpp
// Troca apenas a Accent Color em tempo real derivando TODOS os estados e contrastes:
app.themes().setAccentColor(guik::Color::fromHex(0xE0522DFF), /*animate=*/true);

// Ou segue automaticamente a cor de destaque e Dark/Light/HighContrast do SO:
app.themes().setFollowSystemTheme(true);
app.themes().setFollowSystemAccentColor(true);
```

---

## 3. Catálogo Completo de Tokens (`ThemeTokens`) — Validado WCAG 2.1

Todos os 4 presets oficiais passam no teste automatizado **`guik_tests --wcag`** no CI:
- **Dark Studio / Light Daylight / Soft Neumorphic:** texto normal **`>= 4.5:1`** (AA), bordas de entrada e ícones interativos **`>= 3.0:1`** (WCAG 1.4.11).
- **High Contrast (`HighContrastDark` exibido abaixo; `HighContrastLight` espelhado):** texto **`>= 7.0:1`** (AAA), bordas **`>= 4.5:1`**, `effect.blur_quality = Off`, `focus_ring_width = 3.0 px`.

### 3.1 Cores de Superfície e Fundo (`color.bg.*`)

| Token | Papel Semântico | Dark Studio | Light Daylight | Soft Neumorphic | High Contrast (Dark) |
| :--- | :--- | :---: | :---: | :---: | :---: |
| `color.bg.canvas` | Fundo raiz da janela | `#101216` | `#F4F6FA` | `#20242C` | `#000000` |
| `color.bg.surface` | Painéis, containers e cards padrão | `#181B22` | `#FFFFFF` | `#242832` | `#0A0C10` |
| `color.bg.surface_subtle` | Áreas recuadas, trilhos, cabeçalhos, zebra | `#14171D` | `#EEF1F7` | `#1D2129` | `#12151C` |
| `color.bg.surface_elevated` | Dialogs, popups, dropdowns, menus flutuantes | `#20242E` | `#FFFFFF` | `#2B303C` | `#141820` |
| `color.bg.surface_hover` | Hover em superfícies neutras | `#282E3B` | `#E6ECF5` | `#323847` | `#1F2633` |
| `color.bg.surface_active` | Superfície neutra pressionada | `#303747` | `#D7E0EE` | `#1A1D24` | `#2A3345` |
| `color.bg.surface_selected` | Item, aba, linha ou segmento selecionado | `#1E2E4F` | `#DCE8FF` | `#243456` | `#13346B` |
| `color.bg.input` | Fundo de `Textbox`, `ComboBox`, `DropdownList`, `InputStepper` | `#111419` | `#FFFFFF` | `#1B1E26` | `#000000` |
| `color.bg.input_disabled` | Fundo de controles desabilitados | `#161920` | `#F0F2F6` | `#20232B` | `#14161B` |
| `color.bg.backdrop` | Máscara escurecida atrás de modais | `#00000099` | `#0F172A66` | `#000000A6` | `#000000CC` |
| `color.bg.glass_tint` | Película translúcida sobre Dual Kawase Blur | `#1C2029BF` | `#FFFFFFCC` | `#242832C4` | `#0A0C10FF` |
| `color.bg.glass_fallback` | Fundo quando `effect.blur_quality == Off` | `#1C2029F5` | `#FFFFFFF8` | `#242832F5` | `#0A0C10FF` |
| `color.bg.tooltip` | Fundo de alto contraste de `Tooltip` | `#2A303E` | `#1A202C` | `#313847` | `#000000` |
| `color.bg.snackbar` | Fundo de `Snackbar` / Toast | `#242A37` | `#1A202C` | `#2C3240` | `#0A0C10` |
| `color.bg.skeleton_base` | Base estática de `SkeletonScreen` | `#222733` | `#E2E7F0` | `#2A303C` | `#1E232E` |
| `color.bg.skeleton_shimmer` | Brilho animado de `SkeletonScreen` | `#303748` | `#F4F7FC` | `#394152` | `#343E52` |

### 3.1b Cores de Janela e Borda Customizada (`color.window.*`)

| Token | Papel Semântico | Dark Studio | Light Daylight | Soft Neumorphic | High Contrast (Dark) |
| :--- | :--- | :---: | :---: | :---: | :---: |
| `color.window.titlebar_bg` | Fundo da `TitleBar` ativa | `#14171D` | `#E9EDF5` | `#1D2129` | `#000000` |
| `color.window.titlebar_bg_inactive` | Fundo da `TitleBar` sem foco do SO | `#101216` | `#F4F6FA` | `#191C23` | `#0A0C10` |
| `color.window.border_active` | Contorno externo de 1 px (janela focada) | `#6B758A` | `#7B869C` | `#768198` | `#FFFFFF` |
| `color.window.border_inactive` | Contorno externo em segundo plano | `#3B4252` | `#A9B4C7` | `#434C5E` | `#8C99B0` |
| `color.window.control_hover` | Hover em Minimizar / Maximizar / Pin | `#2A3140` | `#D7DFEC` | `#313847` | `#283244` |
| `color.window.control_active` | Pressionado em Minimizar / Maximizar / Pin | `#343D4F` | `#C3CFE3` | `#191C23` | `#3A4861` |
| `color.window.close_hover` | Hover do botão Fechar (`×`, contraste `>= 4.6:1` com `#FFF`) | `#D11A2A` | `#D11A2A` | `#D11A2A` | `#E01E2F` |
| `color.window.close_active` | Pressionado no botão Fechar (`×`) | `#A61320` | `#A61320` | `#A61320` | `#B01422` |
| `color.window.dirty_indicator` | Ponto de documento modificado (`•`) | `#5B9BFF` | `#2254D8` | `#66A3FF` | `#6EA8FF` |

---

### 3.2 Cores de Texto e Tipografia (`color.text.*`)

| Token | Papel Semântico | Dark Studio | Light Daylight | Soft Neumorphic | High Contrast (Dark) | Contraste Min. |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: |
| `color.text.primary` | Texto principal, títulos, valores ativos | `#F0F4FA` | `#111622` | `#ECF1FA` | `#FFFFFF` | `> 13:1` |
| `color.text.secondary` | Rótulos auxiliares, subtítulos | `#B4BFD4` | `#3B465C` | `#B8C3D9` | `#E2E9F5` | `> 7.5:1` |
| `color.text.muted` | Placeholders, atalhos, réguas de 11 px | `#8E9AB0` | `#556075` | `#9AA6BC` | `#C8D2E3` | **`>= 5.4:1`** *(AA+)* |
| `color.text.disabled` | Texto de controles desabilitados *(isento WCAG, legível)* | `#636E82` | `#7D889C` | `#6D778C` | `#8A94A8` | — |
| `color.text.inverse` | Texto sobre superfícies invertidas (`Tooltip`, `Snackbar`) | `#FFFFFF` | `#FFFFFF` | `#FFFFFF` | `#FFFFFF` | `> 11:1` |
| `color.text.link` | Cor padrão de `Link` e `AnchorLink` | `#70AAFF` | `#1D4ED8` | `#7AB0FF` | `#8CC0FF` | **`>= 6.5:1`** |
| `color.text.link_hover` | Link em hover | `#99C2FF` | `#163BA6` | `#A3C9FF` | `#B8DAFF` | **`>= 8.5:1`** |
| `color.text.link_visited` | Link visitado | `#C09EFF` | `#6D28D9` | `#C9ABFF` | `#D8BFFF` | **`>= 6.2:1`** |

---

### 3.3 Bordas e Divisores (`color.border.*`)

| Token | Papel Semântico | Dark Studio | Light Daylight | Soft Neumorphic | High Contrast (Dark) | Contraste vs `surface` |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: |
| `color.border.subtle` | Divisores puramente decorativos, zebra, grades internas | `#2C3240` | `#D8DFEB` | `#363D4D` | `#6E7B94` | Decorativo |
| `color.border.default` | Limites de inputs, botões outline, checkboxes, menus | `#6B758A` | `#7B869C` | `#768198` | `#B4C1D9` | **`>= 3.2:1`** *(1.4.11)* |
| `color.border.strong` | Bordas em hover/ativo e alças de `Splitter` | `#8A96B0` | `#525E75` | `#94A0BA` | `#FFFFFF` | **`>= 4.8:1`** |
| `color.border.focus` | Anel de foco de teclado (`FocusVisible`) | `#6EA8FF` | `#1D4ED8` | `#78B0FF` | `#FFD43B` | **`>= 6.5:1`** |
| `color.border.accent` | Contorno sólido na Accent Color (cards ativos / `AccentSolid`) | Derivado OKLCH | Derivado OKLCH | Derivado OKLCH | Derivado OKLCH | **`>= 3.2:1`** |
| `color.border.accent_subtle` | Contorno sóbrio em Accent Color para cards e painéis (`AccentSubtle`) | Derivado OKLCH (`60%`) | Derivado OKLCH (`45%`) | Derivado OKLCH (`60%`) | `border.accent` | Decorativo / Sóbrio |
| `color.border.disabled` | Bordas de controles desabilitados | `#333A48` | `#CBD3E0` | `#3B4252` | `#586275` | — |

---

### 3.4 Acento e Status Semânticos com Pares `on_*` (`color.accent.*`, `color.status.*`)

> **Regra de Ouro:** Nunca combine `color.text.inverse` arbitrariamente sobre cores de acento/status. Todo preenchimento colorido usa seu par dedicado `on_*` (derivado automaticamente via `Color::pickContrastingInk()`), garantindo **`>= 4.5:1`** em 100% dos presets e em qualquer `AccentColor` customizada.

| Token | Papel | Dark Studio | Light Daylight | Soft Neumorphic | High Contrast (Dark) | Razão WCAG (`on_*`) |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: |
| `color.accent.primary` | Cor principal (derivada de `AccentColor`) | `#2B64EB` | `#2254D8` | `#2B64EB` | `#6EA8FF` | — |
| `color.accent.on_primary` | Texto/ícone sobre `accent.primary` | `#FFFFFF` | `#FFFFFF` | `#FFFFFF` | `#000000` | **`>= 5.0:1`** (`8.8:1` HC) |
| `color.accent.primary_hover` | Acento em hover | `#2253C9` | `#1B44B3` | `#2253C9` | `#8FC0FF` | **`>= 6.6:1`** |
| `color.accent.primary_active` | Acento pressionado | `#1B44A8` | `#15368F` | `#1B44A8` | `#B3D5FF` | **`>= 8.4:1`** |
| `color.accent.primary_subtle` | Realce suave de fundo | `#2B64EB2E` | `#2254D81F` | `#2B64EB33` | `#6EA8FF38` | Texto `primary` `> 9:1` |
| `color.accent.secondary` | Acento complementar | `#00BFA6` | `#0F766E` | `#0CD1B8` | `#4CEBD5` | — |
| `color.accent.on_secondary` | Texto/ícone sobre `accent.secondary` | `#041412` | `#FFFFFF` | `#041412` | `#000000` | **`>= 5.4:1`** |
| `color.status.info` / `on_info` | Informativo / texto sobre info | `#38BDF8` / `#08121A` | `#0369A1` / `#FFFFFF` | `#38BDF8` / `#08121A` | `#67D4FF` / `#000000` | **`>= 6.0:1`** |
| `color.status.info_subtle` | Fundo suave informativo | `#38BDF824` | `#0369A11A` | `#38BDF826` | `#67D4FF30` | — |
| `color.status.success` / `on_success` | Sucesso / texto sobre sucesso | `#22C55E` / `#09140D` | `#15803D` / `#FFFFFF` | `#2BD46A` / `#09140D` | `#52E888` / `#000000` | **`>= 5.1:1`** |
| `color.status.success_subtle` | Fundo suave sucesso | `#22C55E24` | `#15803D1A` | `#2BD46A26` | `#52E88830` | — |
| `color.status.warning` / `on_warning` | Alerta / texto sobre alerta | `#F59E0B` / `#140D02` | `#F59E0B` / `#140D02` | `#FBBF24` / `#140D02` | `#FFD43B` / `#000000` | **`>= 8.3:1`** |
| `color.status.warning_subtle` | Fundo suave alerta | `#F59E0B24` | `#D977061A` | `#FBBF2426` | `#FFD43B30` | — |
| `color.status.danger` / `on_danger` | Erro / destrutivo / texto sobre erro | `#D12F2F` / `#FFFFFF` | `#C62828` / `#FFFFFF` | `#D12F2F` / `#FFFFFF` | `#FF6B6B` / `#000000` | **`>= 5.0:1`** |
| `color.status.danger_hover` | Destrutivo hover | `#B32424` | `#A61E1E` | `#B32424` | `#FF8F8F` | **`>= 6.4:1`** |
| `color.status.danger_active` | Destrutivo pressionado | `#941C1C` | `#8A1717` | `#941C1C` | `#FFB3B3` | **`>= 8.2:1`** |
| `color.status.danger_subtle` | Fundo suave erro | `#D12F2F28` | `#C628281A` | `#D12F2F2B` | `#FF6B6B33` | — |

---

### 3.5 Tokens Semânticos de Interface Musical e Medição Visual (`color.audio.*`)

> **Acessibilidade para Daltonismo (Redundância Não-Cromática):** Nenhum widget musical depende exclusivamente de cor. `ChannelStateControls` usa letras explícitas (`M`/`S`/`R`) + hachura diagonal em `MuteImplicit`; `LevelMeter` combina zonas de cor com marcações numéricas de dB, divisores horizontais de limiar e badge textual `"CLIP"`; `EqualizerGraph` e `RoutingMatrix` usam números/índices nos nós e cabos.

| Token | Papel | Dark Studio | Light Daylight | Soft Neumorphic | High Contrast (Dark) |
| :--- | :--- | :---: | :---: | :---: | :---: |
| `color.audio.meter_nominal` | Zona nominal (`< -12 dB`) | `#22C55E` | `#15803D` | `#2CE06E` | `#52E888` |
| `color.audio.meter_warning` | Zona alerta (`-12` a `0 dB`) | `#FACC15` | `#CA8A04` | `#FDE047` | `#FFE033` |
| `color.audio.meter_clip` | Saturação / clipping (`>= 0 dB`) | `#E53935` | `#C62828` | `#F44336` | `#FF5C5C` |
| `color.audio.meter_peak_hold` | Linha fina de pico retido | `#F8FAFC` | `#0F172A` | `#FFFFFF` | `#FFFFFF` |
| `color.audio.meter_inactive` | Segmento LED apagado | `#202530` | `#DCE2EC` | `#1C1F26` | `#1E232E` |
| `color.audio.mute_active` / `on_mute` | Mute ativo / texto `M` (`>= 6.0:1`) | `#F97316` / `#160A02` | `#EA580C` / `#FFFFFF` | `#FB822D` / `#160A02` | `#FFA94D` / `#000000` |
| `color.audio.mute_implicit` | Mute implícito (com hachura diagonal) | `#F9731666` | `#EA580C55` | `#FB822D66` | `#FFA94D88` |
| `color.audio.solo_active` / `on_solo` | Solo ativo / texto `S` (`>= 9.7:1`) | `#EAB308` / `#161102` | `#EAB308` / `#161102` | `#F5C419` / `#161102` | `#FFE033` / `#000000` |
| `color.audio.rec_arm_active` / `on_rec_arm` | Record Arm / texto `R` (`>= 5.0:1`) | `#D12F2F` / `#FFFFFF` | `#C62828` / `#FFFFFF` | `#D12F2F` / `#FFFFFF` | `#FF6B6B` / `#000000` |
| `color.audio.transport_play` | Play ativo | `#22C55E` | `#15803D` | `#2CE06E` | `#52E888` |
| `color.audio.transport_record` | Record gravando | `#D12F2F` | `#C62828` | `#E53935` | `#FF6B6B` |
| `color.audio.transport_loop` | Loop ativo | `#38BDF8` | `#0369A1` | `#4CC9FF` | `#67D4FF` |
| `color.audio.transport_metro` | Metrônomo ativo | `#F59E0B` | `#B45309` | `#FBBF24` | `#FFD43B` |
| `color.audio.waveform_fill` | Pico externo da forma de onda | `#4C8DFF` | `#2254D8` | `#5C9AFF` | `#74B0FF` |
| `color.audio.waveform_rms` | Núcleo RMS interno | `#93C5FD` | `#60A5FA` | `#A5CEFF` | `#CCE2FF` |
| `color.audio.waveform_selection` | Seleção de trecho | `#2B64EB38` | `#2254D828` | `#2B64EB3D` | `#6EA8FF4D` |
| `color.audio.playhead` | Ponteiro vertical de timeline | `#FF5A5F` | `#D11A2A` | `#FF6369` | `#FF7075` |
| `color.audio.loop_brace` | Região de loop | `#38BDF855` | `#0369A138` | `#4CC9FF55` | `#67D4FF66` |
| `color.audio.grid_bar` | Linha de compasso principal | `#454E63` | `#94A3B8` | `#4B556B` | `#808FA8` |
| `color.audio.grid_beat` | Linha de batida | `#2E3545` | `#CBD5E1` | `#353D4F` | `#556175` |
| `color.audio.grid_sub` | Linha de subdivisão | `#202533` | `#E2E8F0` | `#282E3D` | `#363E4D` |
| `color.audio.midi_note` | Bloco de nota MIDI | `#2B64EB` | `#2254D8` | `#356EEB` | `#6EA8FF` |
| `color.audio.midi_note_selected` | Nota MIDI selecionada | `#78B0FF` | `#163BA6` | `#85B8FF` | `#FFFFFF` |
| `color.audio.midi_note_muted` | Nota MIDI mutada | `#505A6E` | `#8C97AB` | `#586378` | `#68748A` |
| `color.audio.key_white` / `key_white_pressed` | Tecla branca normal / pressionada | `#E8ECF4` / `#4C8DFF` | `#FFFFFF` / `#2254D8` | `#DCE2EC` / `#4C8DFF` | `#FFFFFF` / `#6EA8FF` |
| `color.audio.key_black` / `key_black_pressed` | Tecla preta normal / pressionada | `#1E222B` / `#2B64EB` | `#222733` / `#1B44B3` | `#252A34` / `#2B64EB` | `#12151C` / `#FFD43B` |
| `color.audio.key_scale_highlight` | Destaque de escala/acorde | `#00C2A8` | `#0F766E` | `#14DBBE` | `#4CEBD5` |
| `color.audio.curve_primary` / `curve_fill` | Curva principal / gradiente sob curva | `#5C9AFF` / `#5C9AFF2E` | `#2254D8` / `#2254D822` | `#66A3FF` / `#66A3FF33` | `#74B0FF` / `#74B0FF3D` |
| `color.audio.curve_band_palette[8]` | 8 cores distintas (EQ/Cabos/Zonas) | Cyan, Blue, Violet, Magenta, Coral, Amber, Lime, Teal | Contrastadas p/ claro | Luminosas | Alto contraste |
| `color.audio.spectrum_fill` / `spectrum_peak` | Espectro FFT / pico retido | `#38BDF82E` / `#38BDF8B8` | `#0369A124` / `#0369A1B0` | `#4CC9FF33` / `#4CC9FFC4` | `#67D4FF44` / `#67D4FFE6` |
| `color.audio.scope_trace` | Traço do osciloscópio | `#22D3EE` | `#0E7490` | `#38E0FA` | `#67E8F9` |
| `color.audio.phase_positive` / `phase_negative` | Fase saudável / cancelamento | `#22C55E` / `#E53935` | `#15803D` / `#C62828` | `#2CE06E` / `#F44336` | `#52E888` / `#FF6B6B` |
| `color.audio.lcd_bg` / `lcd_fg` / `lcd_dim` / `lcd_border` | Painel LCD | `#0B0E13` / `#38E8FF` / `#264959` / `#454E63` | `#121721` / `#4CE0FF` / `#2F4A5E` / `#525E75` | `#10131A` / `#5CEBFF` / `#2A4E61` / `#4B556B` | `#000000` / `#78F2FF` / `#4A7A8C` / `#FFFFFF` |
| `color.audio.pad_inactive` / `playing` / `recording` / `queued` | Estados da `DrumPadGrid` | `#252A36` / `#2B64EB` / `#D12F2F` / `#F59E0B` | `#E2E8F0` / `#2254D8` / `#C62828` / `#D97706` | `#2C313D` / `#2B64EB` / `#D12F2F` / `#FBBF24` | `#141820` / `#6EA8FF` / `#FF6B6B` / `#FFD43B` |
| `color.audio.knob_arc_track` / `fill` / `pointer` | Arco e ponteiro de `Knob` | `#232834` / `#4C8DFF` / `#F8FAFC` | `#CFD8E6` / `#2254D8` / `#141821` | `#1C1F26` / `#5C9AFF` / `#F0F4FA` | `#2A3140` / `#6EA8FF` / `#FFFFFF` |
| `color.audio.fader_track` / `cap` / `unity_mark` | Fenda, alça e marca `0 dB` do `ChannelFader` | `#0E1015` / `#3A4254` / `#38BDF8` | `#B8C4D6` / `#FFFFFF` / `#1D4ED8` | `#14171E` / `#3D4557` / `#4CC9FF` | `#000000` / `#525F78` / `#67D4FF` |

---

### 3.6 Tokens de Neumorfismo SDF (`neu.*`)

| Token | Papel | Dark Studio | Light Daylight | Soft Neumorphic | High Contrast (Dark) |
| :--- | :--- | :---: | :---: | :---: | :---: |
| `neu.surface_base` | Base de extrusão neumórfica | `#1C2029` | `#EAEFF7` | `#242832` | `#0A0C10` |
| `neu.shadow_dark` | Sombra escura projetada / interna | `#080A0ED6` | `#B8C3D6CC` | `#111318E6` | `#00000000` *(desativado)* |
| `neu.shadow_light` | Luz especular oposta | `#363E4F70` | `#FFFFFFEB` | `#3E46579E` | `#00000000` *(usa borda forte)* |
| `neu.light_angle_deg` | Ângulo da fonte de luz virtual | `135.0f` | `135.0f` | `135.0f` | `135.0f` |
| `neu.distance_sm` / `md` / `lg` | Deslocamento (dp) | `2` / `4` / `7` | `2` / `4` / `8` | `3` / `6` / `10` | `0` / `0` / `0` |
| `neu.blur_sm` / `md` / `lg` | Suavidade SDF (dp) | `4` / `8` / `14` | `4` / `9` / `16` | `6` / `12` / `20` | `0` / `0` / `0` |
| `neu.bevel_strength` | Intensidade do chanfro luminoso (`0..1`) | `0.25f` | `0.35f` | `0.55f` | `0.0f` |
| `neu.inset_depth` | Profundidade da sombra interna ao pressionar (dp) | `3.0f` | `3.0f` | `5.0f` | `0.0f` |

---

### 3.7 Tipografia (`typography.*`)

| Token | Tipo | Valor Padrão | Papel |
| :--- | :--- | :--- | :--- |
| `typography.font_ui` | `FontHandle` | **`"Jost"`** (`SIL OFL 1.1`) | Fonte padrão universal para todos os elementos de interface |
| `typography.font_mono` | `FontHandle` | **`"Space Mono"`** (`SIL OFL 1.1`) | Displays LCD/Transport, leituras numéricas dB/Hz/BPM, HEX, tags EXIF e `CodeEditor` |
| `typography.size_xs` .. `size_2xl` | `float` (dp) | `11`, `12`, `14`, `16`, `20`, `26` | Escala tipográfica em `LogicalPx` |
| `typography.weight_*` | `uint16_t` | `400`, `500`, `600`, `700` | `regular`, `medium`, `semibold`, `bold` |
| `typography.line_height_*` | `float` | `1.2`, `1.45`, `1.6` | `tight`, `normal`, `relaxed` |
| `typography.tabular_nums` | `bool` | `true` | Alinhamento numérico rígido sem trepidação horizontal |

---

### 3.8 Raios Universais Derivados (`radius.*`), Espaçamento, Dimensões e Bordas

> **Variáveis Universais de Raio (Ponto Único de Controle):** Nenhum componente define raio hardcoded. Todos os raios do framework são **derivados automaticamente** de duas variáveis universais (`radius.base` e `radius.scale`) em `ThemeTokens::radius`. Alterar `themes.setCornerRadius(base_dp)` (ou `radius.scale = 0.0f` para uma estética 100% reta/quadrada) atualiza **todos os componentes simultaneamente** em tempo real.

```cpp
namespace guik {

struct RadiusTokens {
    float base{4.0f};            // Variável mestra universal (dp) — alterou aqui, muda TODOS os widgets!
    float scale{1.0f};           // Multiplicador global (0.0 = 100% reto, 1.0 = sóbrio padrão, 1.5 = mais suave)
    bool  clamp_pills{false};    // Se true e scale == 0, até cápsulas/switches adotam cantos retos

    // Valores derivados automaticamente por recompute() (acesso O(1) nos shaders SDF):
    float none{0.0f};            // 0
    float xs{2.0f};              // base * 0.50f * scale (teclas de piano, badges internos, ticks)
    float sm{4.0f};              // base * 1.00f * scale (botões, inputs, tabs, faders, dropdowns)
    float md{6.0f};              // base * 1.50f * scale (cards, menus, containers, pads)
    float lg{8.0f};              // base * 2.00f * scale (janelas, dialogs, sheets)
    float xl{12.0f};             // base * 3.00f * scale (overlays grandes)
    float pill{9999.0f};         // Cápsula/círculo (ou 0 se clamp_pills && scale == 0)

    constexpr void recompute() noexcept {
        const float k = base * scale;
        none = 0.0f;
        xs   = k * 0.50f;
        sm   = k * 1.00f;
        md   = k * 1.50f;
        lg   = k * 2.00f;
        xl   = k * 3.00f;
        pill = (clamp_pills && k <= 0.0f) ? 0.0f : 9999.0f;
    }
};

} // namespace guik
```

> **Unidade Canônica (`LogicalPx` / `dp`):** Todos os valores abaixo são expressos em pixels lógicos independentes de densidade. Na renderização, são multiplicados por `effective_scale = os_dpi_scale * effect.user_ui_scale` com *pixel snapping* automático para bordas finas.

| Grupo | Tokens e Valores Padrão (`LogicalPx`) |
| :--- | :--- |
| **`radius.*`** | `base = 4.0`, `scale = 1.0` → derivados: `none = 0`, `xs = 2`, `sm = 4`, `md = 6`, `lg = 8`, `xl = 12`, `pill = 9999` |
| **`spacing.*`** | `xxs = 2`, `xs = 4`, `sm = 8`, `md = 12`, `lg = 16`, `xl = 24`, `2xl = 32` |
| **`sizing.*`** | `control_sm = 24`, `control_md = 32`, `control_lg = 40`, `icon_xs = 12`, `icon_sm = 16`, `icon_md = 20`, `icon_lg = 24`, `icon_xl = 32`, `scrollbar_width = 8`, `scrollbar_hover_width = 10`, `focus_ring_width = 2` (`3` no High Contrast), `focus_ring_offset = 2`, `splitter_thickness = 5`, `titlebar_height = 44`, `titlebar_dialog_height = 36`, `window_resize_border = 6`, `window_control_width = 46` |
| **`border.*`** | `width_thin = 1.0f`, `width_medium = 1.5f`, `width_thick = 2.0f` |

---

### 3.9 Elevação, Efeitos de Blur, Escala e Z-Index (`elevation.*`, `effect.*`, `z_index.*`)

| Grupo | Token | Valor Padrão | Papel |
| :--- | :--- | :--- | :--- |
| **`elevation.*`** | `none`, `sm`, `md`, `lg`, `fab` | `{0,0,0}`, `{0,1,4}`, `{0,6,16}`, `{0,14,32}`, `{0,8,20}` | Sombras analíticas SDF (desativadas no High Contrast, substituídas por bordas fortes) |
| **`effect.*`** | `effect.user_ui_scale` | `1.0f` (`0.75f..2.0f`) | Multiplicador global de zoom da UI em tempo real |
| | `effect.card_border_style` | `CardBorderStyle::AccentSubtle` | Controla globalmente o contorno de `Card`/`Container`: `Neutral`, `AccentSubtle` (acento sóbrio) ou `AccentSolid` (acento 100%) |
| | `effect.blur_quality` | `FastKawase` (`Off` no High Contrast) | Qualidade global de Dual Kawase Backdrop Blur |
| | `effect.backdrop_blur_sm` / `md` / `lg` | `6` / `12` / `20` dp | Raio lógico mapeado para passes/offsets Kawase em `1/4` res (ver [01-architecture.md](01-architecture.md#5-análise-técnica-de-blur-custo-mapeamento-kawase-e-estratégia-de-camadas)) |
| | `effect.opacity_disabled` / `opacity_backdrop` | `0.42f` / `0.55f` | Opacidades semânticas padrão |
| **`z_index.*`** | `base=0`, `sticky=100`, `floating=200`, `drawer=300`, `dropdown=400`, `dialog=500`, `popover=600`, `snackbar=700`, `tooltip=800` | — | Ordem determinística de empilhamento |

---

### 3.10 Movimento e Animações (`motion.*`) — Molas Matematicamente Corretas

Para uma mola com rigidez $k$, amortecimento $c$ e massa $m = 1$, a razão de amortecimento é $\zeta = \frac{c}{2\sqrt{k}}$.
- **$\zeta = 1.0$ (Criticamente Amortecida — ZERO overshoot):** obrigatória para `SideSheet`, `BottomSheet`, `DrawerMenu`, `Accordion` e `Toggle` (jamais abre fresta na borda da janela!).
- **$\zeta < 1.0$ (Subamortecida — opt-in expressiva):** usada apenas em interações lúdicas/elásticas longe das bordas (ex.: retorno ao centro do `XYPad` ou expansão radial do `PieMenu`).

| Token | Tipo | Valor Padrão | $\zeta$ | Papel |
| :--- | :--- | :--- | :-: | :--- |
| `motion.duration_instant` | `float` | `0.0f ms` | — | Atualizações imediatas / `reduced_motion` |
| `motion.duration_fast` | `float` | `100.0f ms` | — | Hover, press, focus ring, toggle |
| `motion.duration_normal` | `float` | `180.0f ms` | — | Dropdowns, tooltips, accordions, tabs |
| `motion.duration_slow` | `float` | `280.0f ms` | — | SideSheet, BottomSheet, Dialog, Carousel |
| `motion.duration_theme_morph` | `float` | `220.0f ms` | — | Crossfade OKLab global entre presets/accent |
| `motion.ease_standard` | `CubicBezier` | `(0.2, 0.0, 0.0, 1.0)` | — | Transições gerais |
| `motion.ease_decelerate` | `CubicBezier` | `(0.0, 0.0, 0.2, 1.0)` | — | Entrada de overlays |
| `motion.ease_accelerate` | `CubicBezier` | `(0.3, 0.0, 1.0, 1.0)` | — | Saída de overlays |
| `motion.spring_snappy` | `SpringConfig` | `{k=400, c=40, m=1}` | **`1.00`** | Criticamente amortecida rápida (Toggle, Tecla, SegmentedButton) |
| `motion.spring_gentle` | `SpringConfig` | `{k=225, c=30, m=1}` | **`1.00`** | Criticamente amortecida suave (SideSheet, BottomSheet, Drawer, Wheel snap — **zero overshoot**) |
| `motion.spring_expressive` | `SpringConfig` | `{k=324, c=26, m=1}` | `0.72` | Subamortecida elástica opt-in (`XYPad` spring-back, `PieMenu`) |
| `motion.reduced_motion` | `bool` | `false` | — | Sincronizável com o SO; zera animações decorativas |
