# Giải bằng OR-Tools CP-SAT

Phần phát biểu mô hình nằm trong [model.md](./model.md). Mô tả đề bài nằm trong [README gốc](../../README.md). Mã nguồn bộ giải nằm trong [solve.py](./solve.py).

Các lệnh bên dưới chạy từ thư mục gốc của dự án, dùng môi trường `.venv` đã cài [requirements.txt](./requirements.txt).

## Chạy riêng một test

```bash
.venv/bin/python solutions/cpsat/solve.py < tests/data/small/sample.txt
# Tổng 60 giây cho dựng mô hình và cả hai pha, 4 luồng tìm kiếm
.venv/bin/python solutions/cpsat/solve.py --time-limit 60 --workers 4 < tests/data/small/sample.txt
```

Kết quả chạy mẫu được CP-SAT chứng minh tối ưu: `R = 5`, `T = 235`, `C = 145`. Thời điểm bắt đầu của từng công việc có thể khác lịch minh họa mà vẫn đạt cùng ba giá trị mục tiêu.

Lịch được in ra stdout theo định dạng đề bài; giá trị mục tiêu và trạng thái từng pha được in ra stderr, kèm một dòng `CPSAT_RESULT` dạng JSON (trạng thái, cờ chứng minh từng mục tiêu, cận, gap, thời gian dựng/giải, RSS đỉnh).

| Tham số | Mặc định | Ý nghĩa |
| --- | --- | --- |
| `--time-limit` | 30 | Tổng số giây cho dựng mô hình và hai pha giải |
| `--workers` | 8 | Số luồng tìm kiếm song song của CP-SAT |
| `--build-time-limit` | bằng `--time-limit` | Giới hạn riêng cho bước dựng mô hình (Linux) |
| `--progress` | tắt | In nghiệm tạm `CPSAT_PROGRESS` để bộ benchmark khôi phục khi phải ngắt tiến trình |

Thời gian được dùng chung: pha chi phí chỉ nhận phần còn lại sau pha makespan. Nếu hết giờ, chương trình xuất nghiệm tốt nhất đã có với trạng thái `feasible`; chỉ `optimal` mới xác nhận đủ ba mục tiêu. Số công việc luôn tối ưu nhờ bước tiền xử lý (xem [model.md](./model.md)).

CP-SAT chạy nhiều luồng, trong khi các heuristic C++ chạy một luồng. Khi so sánh cùng giới hạn thời gian, cần lưu ý CP-SAT dùng nhiều CPU hơn; giảm `--workers` để so sánh công bằng hơn về tài nguyên.

## Chạy so sánh các thuật toán

```bash
.venv/bin/python tests/scripts/benchmark.py --time-limit 30 --memory-mb 2048
```

Mỗi thuật toán và mỗi seed có cùng giới hạn thời gian cho toàn tiến trình và giới hạn không gian địa chỉ trên Linux. Xem [bộ test và lệnh benchmark](../../tests/README.md) và [kết quả CSV](../../tests/results/).
