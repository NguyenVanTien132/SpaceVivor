# SpaceVivor

SpaceVivor là game sinh tồn chơi đơn viết bằng C++17 (raylib, flecs, Dear ImGui). Người chơi chọn một trong ba tàu, hạ địch, nhặt gem, chọn thẻ nâng cấp và đánh boss. Repository chứa mã nguồn, cấu hình build, dữ liệu runtime, asset, kiểm thử tự động và mã tích hợp `rlImGui` cần thiết để build trên Windows.

Thông số tàu, enemy, boss và thẻ nâng cấp nằm trong các file JSON ở `data/`.

## Yêu cầu

- Windows x64.
- Visual Studio 2022 hoặc Build Tools, kèm workload **Desktop development with C++**.
- CMake 3.25 trở lên.
- Ninja.
- vcpkg đã được clone và bootstrap.

Script build tự tìm vcpkg theo thứ tự: biến môi trường `VCPKG_ROOT`, `C:\vcpkg`, rồi `%USERPROFILE%\vcpkg`. Với vị trí khác, đặt biến môi trường trước khi build:

```powershell
$env:VCPKG_ROOT = 'D:\tools\vcpkg'
```

## Bắt đầu nhanh

```powershell
.\scripts\build.ps1
.\build\Release\SpaceVivor.exe
```

Chạy executable từ thư mục gốc để chương trình nạp đúng `data/` và `assets/`. `Play.cmd` làm việc đó và báo lỗi nếu chưa có bản Release.

## Build và kiểm thử

```powershell
.\scripts\build.ps1                 # release: configure, build Release, chạy CTest
.\scripts\build.ps1 -Preset debug   # Debug + CTest
.\scripts\build.ps1 -Preset asan    # Release + AddressSanitizer, output trong build-asan/
.\scripts\build.ps1 -Preset exe     # một file SpaceVivor.exe, data/assets nhúng sẵn, chép vào exe\
.\scripts\build.ps1 -Preset demo    # Release kèm dev-tool: build-demo\Release\SpaceVivor-Demo.exe, chạy bằng Play-Demo.cmd
```

Preset `exe` link tĩnh (triplet `x64-windows-static-release`), tắt test và nhúng `data/` + `assets/` bằng `tools/pack_assets.cpp`. Lần chạy đầu exe giải nén vào thư mục dữ liệu của ứng dụng (`src/app/embedded_assets.cpp`). Bản `release` và `exe` không có dev-tool. Ở bản `debug` và `demo`, nhấn F9 để mở panel dev-tool. Dùng `-Target <tên>` để chỉ build một target, ví dụ `spacevivor_balance` khi chỉnh balance hoặc `spacevivor_benchmark` để đo hiệu năng.

Kiểm thử do CTest gọi: `spacevivor_gtests`, `spacevivor_devtool_tests`, `spacevivor_system_tests`, `spacevivor_director_regressions`, `spacevivor_presentation_regressions`, `spacevivor_pipeline_regressions` và `spacevivor_benchmark_quick`.

## Cấu trúc repository

| Đường dẫn | Vai trò |
|---|---|
| `src/`, `include/` | Mã nguồn C++17: ECS, gameplay, render, UI, input, progression. |
| `data/` | Cấu hình JSON runtime. |
| `assets/` | Ảnh (`art/`), nền, font, âm thanh (`audio/sfx/`, `audio/music/`). |
| `tests/` | Unit test, test hệ thống, benchmark và runner balance headless. |
| `tools/` | Công cụ build (`pack_assets`). |
| `scripts/` | Build và mô phỏng balance; xem [scripts/README.md](scripts/README.md). |
| `third_party/rlImGui/` | Mã nguồn tích hợp Raylib–Dear ImGui cùng giấy phép đi kèm. |
| `CMakeLists.txt`, `CMakePresets.json`, `vcpkg.json` | Cấu hình build và dependency. |

`save/`, `build*/`, `out/` và `imgui.ini` sinh cục bộ và bị gitignore. Kết quả chạy script và báo cáo đặt dưới `out/`.

## Dependency

`vcpkg.json` khai báo `raylib`, `flecs`, `imgui`, `nlohmann-json` và `gtest`. CMake dùng vcpkg để khôi phục chúng khi configure.

## Giấy phép bên thứ ba

`rlImGui` phân phối theo Zlib License tại `third_party/rlImGui/LICENSE`. Font Awesome data đi kèm tuân theo thông báo tại `third_party/rlImGui/extras/FontAwsome_LICENSE.txt`.
