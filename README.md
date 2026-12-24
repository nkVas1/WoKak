**# WoKak**



**Ultra-fast, zero-chrome, native Windows 11 floating card for instant sketches and thoughts.**



**\*\*Workflow:\*\* `Ctrl + Alt + Space` -> sketch or note -> save (`.wkak` / PNG / Clipboard) -> `Esc` back to tray.**



**## Stack**

**- \*\*C++20 / Win32\*\* (zero Electron, zero WebView2, zero external runtime dependencies)**

**- \*\*Direct3D 11 + Direct2D 1.1 + DirectWrite + DirectComposition\*\***

**- \*\*Windows 11 Desktop Acrylic\*\* (`DWMSBT\_TRANSIENTWINDOW`) + rounded DWM corners + Per-Monitor DPI V2**

**- \*\*Target footprint:\*\* \~12–18 MB RAM, 0.0% idle CPU, <10 ms wake from tray**



**## Controls (Milestone 1)**

**| Action | Input |**

**| :--- | :--- |**

**| Summon / Hide card | `Ctrl + Alt + Space` |**

**| Dismiss to tray | `Esc` or `×` button |**

**| Draw ink | Left mouse drag |**

**| Erase stroke | Right mouse drag |**

**| Move card | Drag top bar |**

**| Resize card | Drag edges / corners |**

**| Ink colors | `1` Cyan, `2` Snow, `3` Coral, `4` Lime |**

**| Brush size | `\[` / `]` or Mouse Wheel |**

**| Undo / Redo | `Ctrl + Z` / `Ctrl + Y` (or `Ctrl + Shift + Z`) |**

**| Clear card | `Ctrl + Delete` or clear button |**

**| Quit app | Tray icon -> Right-click -> Exit |**



**## Build (Windows 11 + CMake 3.25+ + MSVC)**



**From \*\*Developer PowerShell for VS\*\* (VS 2022 or VS 2026):**

**```powershell**

**cmake --preset x64-release**

**cmake --build --preset x64-release**

**ctest --preset x64-release --output-on-failure**

**.\\out\\build\\x64-release\\WoKak.exe**



**Or using Visual Studio generator directly:**



**cmake -S . -B build -A x64**

**cmake --build build --config Release**

**ctest --test-dir build -C Release --output-on-failure**

**.\\build\\Release\\WoKak.exe**



**See docs/ARCHITECTURE.md and docs/ROADMAP\_COMMITS.md.**



**#### `docs/ARCHITECTURE.md`**

**```markdown**

**# WoKak Architecture**



**## Design Principles**

**1. \*\*Strict layer separation:\*\***

&#x20;  **- `core/` — Pure C++20 domain model, spring physics, geometry math. Zero Win32 headers. Directly unit-tested via CTest.**

&#x20;  **- `render/` — GPU backend (`D3D11` + `DXGI` + `D2D1` + `DirectWrite` + `DirectComposition`) and vector canvas renderer.**

&#x20;  **- `platform/` — Win32 message loop, single-instance wake, system tray, global hotkey, Win11 DWM Acrylic card window.**

**2. \*\*Native GPU flair over heavy web runtimes:\*\***

&#x20;  **Instead of embedding Chromium/WebView2 for Three.js (\~150–300 MB RAM), WoKak uses native Direct3D 11 + HLSL pixel shaders (raymarched/SDF effects) directly composited through DirectComposition.**

**3. \*\*Zero idle cost:\*\***

&#x20;  **When dismissed to the tray, all animation timers are killed. CPU usage drops strictly to 0.0%.**

**4. \*\*Logical DIP coordinates:\*\***

&#x20;  **All strokes and nodes are stored in device-independent pixels (DIPs, 96 DPI baseline) relative to the card canvas so moving across mixed-DPI monitors keeps geometry razor-sharp.**

**5. \*\*Single source of truth for UI metrics:\*\***

&#x20;  **`CanvasLayout` defines header height and button bounds shared between hit-testing (`OverlayWindow`) and drawing (`CanvasRenderer`).**



**## Dependency Direction**

**```text**

**platform (App, OverlayWindow)**

&#x20;   **├──> render (GraphicsDevice, CanvasRenderer)**

&#x20;   **│       └──> core (Math, Document)**

&#x20;   **└──> core (Math, Document)**



**core/ has zero upward dependencies.**



**#### `docs/ROADMAP\_COMMITS.md`**

**```markdown**

**# Atomic Commit Roadmap**



**- \*\*Commit 01\*\* `chore(repo): initialize project scaffold, presets, manifest, and docs`**

**- \*\*Commit 02\*\* `feat(core): implement math primitives, spring solver, document model, and unit tests`**

**- \*\*Commit 03\*\* `feat(render): add D3D11/DirectComposition/Direct2D GPU surface and acrylic canvas renderer`**

**- \*\*Commit 04\*\* `feat(platform): build Win11 shell with tray icon, global hotkey, and spring overlay window`**

**- \*\*Commit 05\*\* `feat(shaders): integrate native HLSL 3D Living Core orb shader`**

**- \*\*Commit 06\*\* `feat(ink): add Catmull-Rom velocity-sensitive ink, highlighter, and WM\_POINTER pressure`**

**- \*\*Commit 07\*\* `feat(text): add seamless click-anywhere DirectWrite notes with inline formatting`**

**- \*\*Commit 08\*\* `feat(geometry): add hold-to-snap recognizer for lines, arrows, rectangles, and ellipses`**

**- \*\*Commit 09\*\* `feat(ui): add kinetic radial command ring, particle bursts, ghost trace, and pin mode`**

**- \*\*Commit 10\*\* `feat(io): implement .wkak v1 vector format, card deck, native dialogs, and WIC PNG export`**

**- \*\*Commit 11\*\* `chore(polish): add multi-res app icon, settings persistence, cheatsheet, and release hardening`**





