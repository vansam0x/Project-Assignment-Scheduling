# Các heuristic lập lịch bằng C++17

Tất cả thuật toán sử dụng cùng [quy ước mô hình](../cpsat/model.md), xác định chính xác tập công việc tối đa trước khi tìm kiếm. Sau đó so sánh nghiệm theo thứ tự `(makespan, cost)`. Không có bảo đảm tối ưu cho hai tiêu chí này.

## Các thuật toán

| Tên CLI | Cách xây dựng hoặc cải thiện lịch |
| --- | --- |
| `greedy` | Duyệt theo thứ tự topo Kahn; chọn đội hoàn thành sớm nhất, hòa thì chọn chi phí thấp. Không polish, dùng làm mốc so sánh |
| `sa` | Simulated annealing trên cùng lân cận với Tabu: mỗi bước thử một nước ngẫu nhiên, 3/4 là nước trên đường găng, 1/4 là nước chuyển một việc sang đội rẻ hơn; cho phép tạm nhận bước xấu |
| `tabu` | Tabu search trên đường găng của lịch hiện tại (xem bên dưới) |

ALNS được triển khai riêng trong [chương trình ALNS](../alns/README.md), không thuộc CLI heuristic này.

SA và Tabu dùng cùng lân cận (xem [Tabu search](#tabu-search)) và chỉ khác nhau ở cách chọn nước đi: SA thử một nước ngẫu nhiên và nhận nó theo xác suất annealing, cùng công thức nhiệt độ và chấp nhận như [ALNS](../alns/README.md); Tabu thử nhiều nước rồi đi theo nước tốt nhất không bị cấm. Phiên bản SA trước đổi chỗ hai việc ngẫu nhiên bất kỳ; phần lớn các nước đó không chạm tới đường găng nên không làm đổi makespan. Thử trộn lại 20% bước đổi chỗ ngẫu nhiên cho kết quả kém hơn, nên không giữ.

## Nghiệm khởi đầu của SA, ALNS và Tabu

SA, ALNS và Tabu bắt đầu từ lịch tốt hơn trong hai lịch sau, cả hai đều chọn đội hoàn thành sớm nhất:

1. Lịch greedy (thứ tự topo).
2. Lịch theo độ dài đường còn lại: điểm ưu tiên được tính ngược thứ tự topo

$$
b_i = d_i + \max_{j \in Succ(i)} b_j,
$$

trong đó giá trị max của tập rỗng bằng 0, chỉ xét các việc được chọn; việc có $b_i$ lớn được ưu tiên trước. Đây là độ dài đường còn lại trên đồ thị tiền nhiệm, chưa tính hàng đợi của đội; không phải đường găng chính xác của lịch có giới hạn tài nguyên.

Trong benchmark trước, lịch đường găng một mình tốt hơn SA/ALNS khởi đầu từ greedy trên `bottleneck`, `scale200` và `scale500_2026`, nên nó được dùng làm điểm khởi đầu thay vì một thuật toán riêng. Các lịch ưu tiên sau đổi chỗ được bộ giải mã sửa theo tiền nhiệm; luôn có lịch hợp lệ. SA, ALNS và Tabu không bao giờ trả về nghiệm kém hơn cả greedy lẫn lịch đường găng.

## Tabu search

**Đường găng.** Từ lịch hiện tại, đi ngược từ một việc kết thúc đúng makespan: mỗi bước chuyển sang việc tiền nhiệm, hoặc việc liền trước trên cùng đội, kết thúc đúng lúc việc đang xét bắt đầu (cạnh chặt). Dừng khi thời điểm bắt đầu do thời điểm sẵn sàng của đội hoặc một khoảng trống quyết định. Khi có nhiều cạnh chặt hoặc nhiều việc cùng kết thúc tại makespan, chọn ngẫu nhiên, nên mỗi vòng có thể xét một đường găng khác.

**Lân cận.** Mỗi vòng sinh các nước đi:

1. Chuyển một việc trên đường găng sang một đội hợp lệ khác.
2. Đổi thứ tự ưu tiên của hai việc găng liền kề trên cùng đội (việc sau được giải mã trước).
3. Thêm 8 nước giảm chi phí: chuyển một việc ngẫu nhiên, găng hay không, sang một đội rẻ hơn ngẫu nhiên. Các nước này giúp giảm chi phí khi makespan đã không giảm được nữa, ví dụ khi đạt cận dưới.

Lấy ngẫu nhiên tối đa 24 nước loại 1–2, cộng các nước loại 3. Giải mã từng nước, các việc khác giữ đội, rồi đi theo nước tốt nhất theo `(makespan, cost)` trong số nước được phép, kể cả khi nó kém hơn lịch hiện tại.

**Danh sách tabu.** Việc vừa được di chuyển (cả hai việc với nước đổi chỗ) bị cấm di chuyển lại trong 5–14 vòng, chọn ngẫu nhiên. Nước bị cấm vẫn được nhận nếu cho lịch tốt hơn nghiệm tốt nhất (aspiration).

**Khởi động lại.** Sau 100 vòng không cải thiện nghiệm tốt nhất, quay về nghiệm tốt nhất chưa polish, đổi đội ngẫu nhiên cho 2–4 việc rồi tiếp tục.

Mỗi nghiệm có makespan không lớn hơn nghiệm tốt nhất được polish trên bản sao, như SA và ALNS. Các hàm sinh nước đi (`criticalChain`, `criticalMoves`, `randomCriticalMove`, `cheaperTeamMove`, `applyMove`) nằm trong phần dùng chung và cũng được SA và toán tử xóa đường găng của ALNS sử dụng.

Các thuật toán `lpt` và `multistart` trước đây đã được bỏ: trong benchmark, chúng không tốt nhất riêng ở test nào (luôn thua hoặc hòa lịch đường găng, SA hoặc ALNS).

## Phần dùng chung (`solutions/common/scheduling.hpp`)

- **Bộ giải mã chèn vào khoảng trống.** Mỗi đội lưu danh sách khoảng bận đã sắp xếp. Công việc được đặt vào khoảng trống sớm nhất đủ dài, bắt đầu không sớm hơn thời điểm kết thúc của các việc tiền nhiệm và thời điểm sẵn sàng của đội, thay vì luôn nối vào cuối lịch đội.
- **Polish chi phí (`improveCost`).** Giữ nguyên mọi công việc khác, lần lượt chuyển từng việc sang đội rẻ hơn nếu đội đó còn khoảng trống trong cửa sổ `[kết thúc muộn nhất của việc tiền nhiệm, bắt đầu sớm nhất của việc kế tiếp]` và không vượt makespan hiện tại. Lặp đến khi không còn cải thiện. Makespan không bao giờ tăng.
- **Cập nhật nghiệm tốt nhất (`updateBest`).** Ứng viên có makespan không lớn hơn nghiệm tốt nhất được polish trên một bản sao rồi mới so sánh. Bản polish không đưa ngược vào trạng thái tìm kiếm: đội rẻ hơn mà nó chọn sẽ kéo các lần giải mã sau về makespan dài hơn (đã đo trên bộ stress).
- **Cận dưới makespan.** Chuỗi tiền nhiệm dài nhất, trong đó mỗi việc bắt đầu không sớm hơn thời điểm sẵn sàng nhỏ nhất của các đội làm được nó. Khi nghiệm tốt nhất đạt cận này, SA và ALNS không nhận bước làm tăng makespan nữa mà chỉ đi ngang trên cùng makespan.
- Khi đọc dữ liệu, mỗi cặp (công việc, đội) chỉ giữ chi phí nhỏ nhất, các lựa chọn được sắp xếp theo chi phí tăng dần.

`greedy` không polish để làm mốc so sánh; `sa`, `tabu` và ALNS đều polish nghiệm trả về.

## Biên dịch và chạy

Từ thư mục gốc:

```bash
cmake -S . -B .build -DCMAKE_BUILD_TYPE=Release
cmake --build .build --target heuristics --parallel
# Tham số: thuật toán, số vòng lặp, seed
.build/heuristics greedy 0 0 < tests/data/small/sample.txt
.build/heuristics sa 2000 1 < tests/data/small/sample.txt
.build/heuristics tabu 2000 1 < tests/data/small/sample.txt
```

`greedy` không dùng số vòng lặp hoặc seed. Lịch xuất stdout theo đề bài; tóm tắt thuật toán/mục tiêu xuất stderr. Cùng seed tái lập trong cùng môi trường C++/thư viện chuẩn; không hứa cùng chuỗi ngẫu nhiên giữa mọi thư viện chuẩn khác nhau.

Chi phí và tổng thời gian phải nằm trong miền `long long`, các phép tính cần đủ khoảng an toàn để không tràn số. Dữ liệu benchmark sử dụng giá trị nhỏ, đã kiểm tra các cận đề bài.

## So sánh và kiểm thử

```bash
.venv/bin/python tests/unit/test_cpp.py
.venv/bin/python tests/scripts/benchmark.py
# Chỉ chạy stress, tăng ngân sách tìm kiếm
.venv/bin/python tests/scripts/benchmark.py --suite stress --time-limit 60 --memory-mb 4096
```

Script chạy lại CP-SAT, greedy, SA, ALNS và Tabu với cùng `--time-limit` (mặc định tổng 30 giây) và `--memory-mb` (mặc định 2048 MiB không gian địa chỉ) cho mỗi lượt. Chỉ cần một lệnh; không cần chạy CP-SAT trước. ALNS, SA và Tabu tìm kiếm theo thời gian, dùng seed 1/2/3; greedy chạy một lần và kết thúc sớm. Kết quả của mỗi lần gọi được ghi trực tiếp vào [tests/results/](../../tests/results/README.md), gồm `config.csv`, `runs.csv`, `comparison.csv` và `timing.csv`; lần chạy mới ghi đè kết quả cũ. Trong chế độ giới hạn thời gian, cùng seed không bảo đảm cùng kết quả vì số vòng hoàn thành phụ thuộc tốc độ máy.

Xem [kết quả đo thực tế dạng CSV](../../tests/results/).
