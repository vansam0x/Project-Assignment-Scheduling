# Phát biểu mô hình CP-SAT

Mô hình dùng quy hoạch ràng buộc (constraint programming) với bộ giải CP-SAT của OR-Tools. Thay vì mô hình MILP theo cặp với big-M và một biến thứ tự cho mỗi cặp công việc cùng đội, mỗi lựa chọn phân công được biểu diễn bằng một **khoảng thời gian tùy chọn** (optional interval); ràng buộc toàn cục `NoOverlap` trên mỗi đội thay thế toàn bộ các cặp bất đẳng thức không chồng lấn.

### Quy ước của mô hình

- Mỗi đội chỉ thực hiện tối đa một công việc tại một thời điểm; công việc không bị ngắt giữa chừng.
- Chọn một công việc thì phải chọn tất cả tiền nhiệm của nó. Công việc kế tiếp có thể bắt đầu ngay lúc tiền nhiệm kết thúc.
- Thời gian bắt đầu là số nguyên. Các thời điểm sẵn sàng dương bảo đảm công việc được chọn bắt đầu tại thời điểm dương.
- Mã nguồn đọc chi phí nguyên, có thể âm. Nếu lặp một cặp công việc–đội, giữ chi phí nhỏ nhất.
- Khi không chọn được công việc nào, xuất `0` và quy ước makespan bằng `0`, mở rộng quy định “R nguyên dương” để biểu diễn trường hợp này.

Hai quy ước đầu là cách diễn giải được dùng cho lời giải này; đề gốc chưa khẳng định rõ chúng.

### Tiêu chí 1 được giải chính xác trước khi dựng mô hình

Một công việc không thể xuất hiện trong lịch hợp lệ nếu nó không có đội nào làm được, nằm trên chu trình trước–sau (thời lượng dương nên chu trình không thể thỏa), hoặc có một tổ tiên thuộc hai loại trên. Duyệt Kahn loại các công việc này. Mọi công việc còn lại đều xếp được — chẳng hạn nối tiếp theo thứ tự topo sau khi các đội sẵn sàng, vì không có hạn chót. Do đó tập còn lại `V` là tập công việc tối đa duy nhất, `R_opt = |V|`, và mô hình chỉ chứa các công việc trong `V` với điều kiện bắt buộc lập lịch. Không cần pha tối đa số công việc.

### Tập hợp, hằng số và biến

Gọi `A_i` là tập đội làm được công việc `i ∈ V`, `E` là tập quan hệ trước–sau giữa các công việc trong `V`.

`H` là makespan của lịch tham lam ban đầu (xếp theo thứ tự topo, chọn đội hoàn thành sớm nhất, hòa thì chọn chi phí thấp). Đây là cận trên hợp lệ của makespan tối ưu, nên có thể giới hạn mọi biến thời gian trong `[0, H]` mà không mất nghiệm tối ưu. Từ đồ thị tiền nhiệm, tính:

$$
\text{head}_i=\max\Big(\min_{j\in A_i}s_j,\ \max_{(a,i)\in E}(\text{head}_a+d_a)\Big),\qquad
\text{tail}_i=d_i+\max_{(i,b)\in E}\text{tail}_b,
$$

với max của tập rỗng bằng 0. Mọi lịch có makespan không quá `H` thỏa $\text{head}_i \le u_i \le H-\text{tail}_i$. Lựa chọn đội `j` bị bỏ khi $\max(s_j,\text{head}_i) > H-\text{tail}_i$.

| Biến | Miền | Ý nghĩa |
| --- | --- | --- |
| $u_i$, $i\in V$ | $\mathbb Z\cap[\text{head}_i, H-\text{tail}_i]$ | Thời điểm bắt đầu |
| $x_{ij}$, $j\in A_i$ | $\{0,1\}$ | Giao công việc i cho đội j |
| $I_{ij}$ | khoảng tùy chọn | $[u_i, u_i+d_i)$, chỉ tồn tại khi $x_{ij}=1$ |
| $T$ | $\mathbb Z\cap[0,H]$ | Thời điểm hoàn thành toàn bộ lịch |

### Ràng buộc

Mỗi công việc có đúng một đội hợp lệ:

$$
\sum_{j\in A_i}x_{ij}=1\quad\forall i\in V.
$$

Thời điểm đội sẵn sàng (ràng buộc có điều kiện, không cần big-M):

$$
x_{ij}=1\ \Rightarrow\ u_i\ge s_j.
$$

Quan hệ trước–sau:

$$
u_b\ge u_a+d_a\quad\forall(a,b)\in E.
$$

Không chồng lấn trên mỗi đội:

$$
\text{NoOverlap}\big(\{I_{ij}: i\in V,\ j\in A_i\}\big)\quad\forall j.
$$

Makespan, chỉ cần xét các công việc không có hậu duệ:

$$
T\ge u_i+d_i\quad\forall i\in V \text{ không có công việc kế tiếp}.
$$

### Hai lần giải theo thứ tự ưu tiên

1. Tối thiểu `T`, thu được `T_opt`.
2. Thêm ràng buộc `T ≤ T_opt`, tối thiểu tổng chi phí

$$
C=\sum_{i\in V}\sum_{j\in A_i}c_{ij}x_{ij}.
$$

Mỗi lần giải nhận nghiệm tốt nhất hiện có làm gợi ý (solution hint) đầy đủ, nên CP-SAT luôn bắt đầu từ một lịch khả thi. Chỉ sang pha chi phí khi pha makespan được chứng minh `OPTIMAL`. Nếu hết thời gian, chương trình xuất nghiệm tốt nhất đã có — ít nhất là lịch tham lam — với trạng thái `feasible`. Vì vậy CP-SAT không bao giờ trả về nghiệm kém hơn greedy và luôn đạt `R_opt`.

Khác với MILP, CP-SAT làm việc trên số nguyên chính xác, không có dung sai dấu phẩy động.

### Kích thước mô hình và giới hạn

Mô hình có `|V| + K` biến và `K` khoảng tùy chọn, tuyến tính theo dữ liệu, thay vì $\sum_j\binom{|A_j|}{2}$ biến thứ tự của MILP theo cặp (khoảng 10⁷ với dữ liệu lớn nhất). Tuy nhiên, với hàng chục nghìn khoảng tùy chọn, bước *probing* trong presolve của CP-SAT có thể tiêu hết ngân sách thời gian mà chưa bắt đầu tìm kiếm; bộ giải tắt probing khi mô hình có hơn 2000 khoảng. Trên các test lớn nhất, CP-SAT thường chỉ cải thiện một phần lịch tham lam trong 30 giây và hiếm khi chứng minh được tối ưu.
