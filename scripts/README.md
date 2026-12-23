# Scripts

Chạy từ thư mục gốc repository. Kết quả sinh ra đặt dưới `out/` (gitignore).

## Build

| Script | Vai trò |
|---|---|
| `build.ps1` | Configure, build và test qua CMake workflow preset (`release`, `debug`, `asan`, `exe`, `demo`). Xử lý vcvars, vcpkg root và `rc.exe`. |
| `msvc_environment.ps1` | Tìm MSVC và Windows SDK; dùng chung bởi `build.ps1`. |

## Art

| Script | Vai trò |
|---|---|
| `import_pixel_art.py DIR [tiền tố id,...]` | Nhập PNG xuất từ toolkit `pixelfx-topdown/` vào `assets/art/` và cập nhật manifest. |

## Balance (`balance/`)

Cần `build/Release/spacevivor_balance.exe`: `.\scripts\build.ps1 -Target spacevivor_balance`. Bot chạy code ECS thật, mỗi ván một process riêng; kết quả là mô phỏng, chỉ cho xu hướng.

| Script | Vai trò |
|---|---|
| `balance_sweep.py OUT` | Chạy nhiều seed × tàu × policy bot (`--policies`, `--seeds`, `--seconds`, `--resume`). Nguồn dữ liệu cho các script phân tích. |
| `balance_experiment.py NAME --set FILE:path=value` | Chạy sweep trên bản sao đã vá của `data/`, không đụng file thật; in bảng kết quả. |
| `balance_table.py DIR` | Bảng sống sót, kill, boss, sát thương nhận theo policy × tàu. |

## Benchmark (`benchmark/`)

Cần `build/Release/spacevivor_benchmark.exe`: `.\scripts\build.ps1 -Target spacevivor_benchmark`. Chạy `build\Release\spacevivor_benchmark.exe` từ thư mục gốc, kết quả CSV nằm trong `out/benchmark/<yyyy-mm-dd_hhmm>/`.

| Script | Vai trò |
|---|---|
| `plot.py [DIR]` | Vẽ biểu đồ PNG từ một thư mục kết quả (mặc định là thư mục mới nhất) vào `DIR/plots/`. Mỗi điểm là median của các lần lặp; ở biểu đồ thời gian frame, nhánh thứ hai được vẽ theo median của tỉ số từng cặp lần lặp so với nhánh đầu, và script in cảnh báo khi cùng một nhánh lệch quá 1,25 lần giữa các lần lặp. Cần matplotlib, là yêu cầu tuỳ chọn: `pip install matplotlib`. |
