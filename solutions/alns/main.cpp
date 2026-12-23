#include "../common/scheduling.hpp"

using namespace std;
using namespace scheduling;

class AlnsSolver {
public:
    AlnsSolver(const Problem& problem, unsigned seed, double seconds = 0)
        : problem_(problem), random_(seed), decoder_(problem, random_),
          unassigned_(problem.jobCount, -1), clock_(seconds),
          bound_(problem.makespanLowerBound()) {}

    Schedule alns(int iterations) {
        Schedule current = initialSchedule(problem_, decoder_);
        Schedule best = current;
        improveCost(problem_, best);
        checkpoint(best);
        vector<double> weights(9, 1.0);
        for (int iteration = 0;
             iteration < iterations && !current.order.empty() && !clock_.expired(); ++iteration) {
            discrete_distribution<int> select(weights.begin(), weights.end());
            const int operation = select(random_);
            const int destroy = operation / 3;
            const auto repair = static_cast<RepairPolicy>(operation % 3);
            Schedule candidate = perturbAndRepair(current, destroy, repair);
            double reward = 0.1;
            if (updateBest(problem_, candidate, best)) reward = 8.0;
            if (candidate.betterThan(current)) {
                current = candidate;
                reward = max(reward, 4.0);
            } else if (acceptWorse(candidate, current, best,
                                   clock_.progress(iteration, iterations), bound_, random_)) {
                current = candidate;
                reward = max(reward, 1.0);
            }
            weights[operation] = 0.9 * weights[operation] + 0.1 * reward;
        }
        return best;
    }

private:
    const Problem& problem_;
    mt19937 random_;
    ScheduleDecoder decoder_;
    vector<int> unassigned_;
    SearchClock clock_;
    Time bound_;

    Cost assignmentCost(const Schedule& schedule, int job) const {
        Cost cost = numeric_limits<Cost>::max();
        for (const auto& option : problem_.options[job]) {
            if (option.team == schedule.team[job]) cost = min(cost, option.cost);
        }
        return cost;
    }

    Schedule perturbAndRepair(const Schedule& current, int destroy, RepairPolicy repair) {
        vector<int> removed = current.order;
        if (destroy == 0) {
            shuffle(removed.begin(), removed.end(), random_);
        } else if (destroy == 1) {
            // Critical jobs first (they set the makespan), then the latest-finishing jobs.
            auto chain = criticalChain(problem_, current, random_).jobs;
            shuffle(chain.begin(), chain.end(), random_);
            vector<bool> critical(problem_.jobCount, false);
            for (int job : chain) critical[job] = true;
            stable_sort(removed.begin(), removed.end(), [&](int a, int b) {
                if (critical[a] != critical[b]) return bool(critical[a]);
                return current.start[a] + problem_.duration[a] >
                       current.start[b] + problem_.duration[b];
            });
            stable_sort(removed.begin(), removed.begin() + chain.size(), [&](int a, int b) {
                return find(chain.begin(), chain.end(), a) < find(chain.begin(), chain.end(), b);
            });
        } else {
            stable_sort(removed.begin(), removed.end(), [&](int a, int b) {
                return assignmentCost(current, a) > assignmentCost(current, b);
            });
        }
        // Small neighborhoods: remove 2-15% of the jobs, then reinsert each one near its old
        // priority position so the rest of the order keeps its structure.
        const double fraction = 0.02 + 0.13 * (random_() % 1000) / 999.0;
        const int count = max(1, static_cast<int>(current.order.size() * fraction));
        removed.resize(count);
        vector<int> position(problem_.jobCount, 0);
        for (int index = 0; index < static_cast<int>(current.order.size()); ++index) {
            position[current.order[index]] = index;
        }
        vector<bool> erased(problem_.jobCount, false);
        vector<int> preferred = current.team;
        vector<int> order;
        for (int job : removed) {
            erased[job] = true;
            preferred[job] = -1;
        }
        for (int job : current.order) {
            if (!erased[job]) order.push_back(job);
        }
        sort(removed.begin(), removed.end(), [&](int a, int b) { return position[a] < position[b]; });
        const int window = max(2, count);
        for (int job : removed) {
            const int shift = static_cast<int>(random_() % (2 * window + 1)) - window;
            const int target = clamp(position[job] + shift, 0, static_cast<int>(order.size()));
            order.insert(order.begin() + target, job);
        }
        return decoder_.decode(order, preferred, repair);
    }
};

int main(int argc, char** argv) {
    try {
        const int iterations = argc > 1 ? stoi(argv[1]) : 5000;
        const unsigned seed = argc > 2 ? stoul(argv[2]) : 1;
        if (iterations < 0 || argc > 4) {
            throw runtime_error("Usage: alns [iterations >= 0] [seed] [seconds > 0]");
        }
        const double seconds = argc > 3 ? stod(argv[3]) : 0;
        if (argc > 3 && seconds <= 0) throw runtime_error("Seconds must be positive");
        const auto problem = Problem::read(cin);
        AlnsSolver solver(problem, seed, seconds);
        const auto schedule = solver.alns(iterations);
        schedule.write(cout);
        cerr << "count=" << schedule.order.size() << " makespan=" << schedule.makespan
                  << " cost=" << schedule.cost << " seed=" << seed
                  << " iterations=" << iterations << '\n';
    } catch (const exception& error) {
        cerr << error.what() << '\n';
        return 2;
    }
    return 0;
}
