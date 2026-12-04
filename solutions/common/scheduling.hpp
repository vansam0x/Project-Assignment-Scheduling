#ifndef PROJECT_SCHEDULING_HPP
#define PROJECT_SCHEDULING_HPP

#include <bits/stdc++.h>

namespace scheduling {

using namespace std;

using Time = long long;
using Cost = long long;

struct AssignmentOption {
    int team;
    Cost cost;
};

class Problem {
public:
    int jobCount = 0;
    int teamCount = 0;
    vector<int> duration;
    vector<Time> release;
    vector<vector<int>> predecessors;
    vector<vector<int>> successors;
    vector<vector<AssignmentOption>> options;
    vector<bool> eligible;
    vector<int> topologicalOrder;

    static Problem read(istream& input) {
        Problem problem;
        int edgeCount;
        if (!(input >> problem.jobCount >> edgeCount) || problem.jobCount < 1 || edgeCount < 0) {
            throw runtime_error("Invalid job/edge count");
        }
        const int n = problem.jobCount;
        problem.predecessors.resize(n);
        problem.successors.resize(n);
        for (int edge = 0; edge < edgeCount; ++edge) {
            int before, after;
            if (!(input >> before >> after) || before < 1 || before > n || after < 1 || after > n) {
                throw runtime_error("Invalid precedence edge");
            }
            --before;
            --after;
            problem.predecessors[after].push_back(before);
            problem.successors[before].push_back(after);
        }
        problem.duration.resize(n);
        for (int& value : problem.duration) {
            if (!(input >> value) || value < 1) throw runtime_error("Invalid duration");
        }
        if (!(input >> problem.teamCount) || problem.teamCount < 1) {
            throw runtime_error("Invalid team count");
        }
        problem.release.resize(problem.teamCount);
        for (Time& value : problem.release) {
            if (!(input >> value) || value < 1) throw runtime_error("Invalid release time");
        }
        int optionCount;
        if (!(input >> optionCount) || optionCount < 0) {
            throw runtime_error("Invalid assignment count");
        }
        problem.options.resize(n);
        for (int index = 0; index < optionCount; ++index) {
            int job, team;
            Cost cost;
            if (!(input >> job >> team >> cost) || job < 1 || job > n || team < 1 ||
                team > problem.teamCount) {
                throw runtime_error("Invalid assignment");
            }
            problem.options[job - 1].push_back({team - 1, cost});
        }
        string extra;
        if (input >> extra) throw runtime_error("Unexpected trailing input");
        // Keep only the cheapest option per (job, team), ordered by cost.
        for (auto& list : problem.options) {
            sort(list.begin(), list.end(), [](const AssignmentOption& a, const AssignmentOption& b) {
                return tie(a.team, a.cost) < tie(b.team, b.cost);
            });
            list.erase(unique(list.begin(), list.end(),
                              [](const AssignmentOption& a, const AssignmentOption& b) {
                                  return a.team == b.team;
                              }),
                       list.end());
            stable_sort(list.begin(), list.end(),
                        [](const AssignmentOption& a, const AssignmentOption& b) {
                            return a.cost < b.cost;
                        });
        }
        problem.selectEligibleJobs();
        return problem;
    }

    // Longest precedence chain where each job starts no earlier than the earliest release
    // among its teams. No schedule of the eligible jobs can finish before this.
    Time makespanLowerBound() const {
        vector<Time> finish(jobCount, 0);
        Time bound = 0;
        for (int job : topologicalOrder) {
            Time start = numeric_limits<Time>::max();
            for (const auto& option : options[job]) start = min(start, release[option.team]);
            for (int predecessor : predecessors[job]) start = max(start, finish[predecessor]);
            finish[job] = start + duration[job];
            bound = max(bound, finish[job]);
        }
        return bound;
    }

    Cost optionCost(int job, int team) const {
        for (const auto& option : options[job]) {
            if (option.team == team) return option.cost;
        }
        throw runtime_error("Team is not eligible for job");
    }

private:
    void selectEligibleJobs() {
        vector<int> remaining(jobCount);
        queue<int> ready;
        eligible.assign(jobCount, false);
        for (int job = 0; job < jobCount; ++job) {
            remaining[job] = static_cast<int>(predecessors[job].size());
            if (remaining[job] == 0) ready.push(job);
        }
        // Unvisited cycles and their descendants cannot be selected. Missing
        // assignment options propagate exclusion along the topological traversal.
        while (!ready.empty()) {
            const int job = ready.front();
            ready.pop();
            eligible[job] = !options[job].empty();
            for (int predecessor : predecessors[job]) {
                eligible[job] = eligible[job] && eligible[predecessor];
            }
            if (eligible[job]) topologicalOrder.push_back(job);
            for (int successor : successors[job]) {
                if (--remaining[successor] == 0) ready.push(successor);
            }
        }
    }
};

struct Schedule {
    vector<int> order;
    vector<int> team;
    vector<Time> start;
    Time makespan = 0;
    Cost cost = 0;

    bool betterThan(const Schedule& other) const {
        return tie(makespan, cost) < tie(other.makespan, other.cost);
    }

    void write(ostream& output) const {
        output << order.size() << '\n';
        for (int job : order) {
            output << job + 1 << ' ' << team[job] + 1 << ' ' << start[job] << '\n';
        }
    }
};

// Busy intervals of one team, sorted and disjoint. Jobs may be placed into idle gaps.
class Timeline {
public:
    // Earliest start >= from where a job of length `length` fits.
    Time earliestFit(Time from, Time length) const {
        auto it = upper_bound(busy_.begin(), busy_.end(), from,
                              [](Time value, const pair<Time, Time>& interval) {
                                  return value < interval.second;
                              });
        Time start = from;
        for (; it != busy_.end(); ++it) {
            if (start + length <= it->first) break;
            start = max(start, it->second);
        }
        return start;
    }

    void insert(Time start, Time end) {
        busy_.insert(lower_bound(busy_.begin(), busy_.end(), make_pair(start, end)), {start, end});
    }

    void erase(Time start) {
        auto it = lower_bound(busy_.begin(), busy_.end(), make_pair(start, numeric_limits<Time>::min()));
        busy_.erase(it);
    }

private:
    vector<pair<Time, Time>> busy_;
};

enum class RepairPolicy { EarliestFinish, Cheapest, RandomizedFinish };

class ScheduleDecoder {
public:
    ScheduleDecoder(const Problem& problem, mt19937& random)
        : problem_(problem), random_(random) {}

    Schedule decode(const vector<int>& order, const vector<int>& preferredTeam,
                    RepairPolicy policy = RepairPolicy::EarliestFinish) {
        Schedule schedule;
        const int n = problem_.jobCount;
        schedule.team.assign(n, -1);
        schedule.start.assign(n, 0);
        vector<int> rank(n, n), remaining(n);
        vector<Time> finish(n, 0);
        vector<Timeline> timeline(problem_.teamCount);
        for (int index = 0; index < static_cast<int>(order.size()); ++index) {
            rank[order[index]] = index;
        }
        using RankedJob = pair<int, int>;
        priority_queue<RankedJob, vector<RankedJob>, greater<RankedJob>> ready;
        for (int job : problem_.topologicalOrder) {
            remaining[job] = static_cast<int>(problem_.predecessors[job].size());
            if (remaining[job] == 0) {
                ready.push({rank[job], job});
            }
        }
        while (!ready.empty()) {
            const int job = ready.top().second;
            ready.pop();
            Time earliest = 0;
            for (int predecessor : problem_.predecessors[job]) {
                earliest = max(earliest, finish[predecessor]);
            }
            auto bestScore = make_tuple(numeric_limits<Time>::max(), Cost{0}, 0);
            Time chosenStart = 0;
            Cost chosenCost = 0;
            int chosenTeam = -1;
            for (const auto& option : problem_.options[job]) {
                if (preferredTeam[job] >= 0 && preferredTeam[job] != option.team) continue;
                const Time start = timeline[option.team].earliestFit(
                    max(earliest, problem_.release[option.team]), problem_.duration[job]);
                Time primary = policy == RepairPolicy::Cheapest ? option.cost
                                                               : start + problem_.duration[job];
                if (policy == RepairPolicy::RandomizedFinish) {
                    primary += random_() % (problem_.duration[job] + 1);
                }
                const Cost secondary = policy == RepairPolicy::Cheapest
                                           ? start + problem_.duration[job]
                                           : option.cost;
                const auto score = make_tuple(primary, secondary, option.team);
                if (score < bestScore) {
                    bestScore = score;
                    chosenTeam = option.team;
                    chosenStart = start;
                    chosenCost = option.cost;
                }
            }
            if (chosenTeam < 0) {
                throw runtime_error("Decoder could not assign an eligible job");
            }
            schedule.team[job] = chosenTeam;
            schedule.start[job] = chosenStart;
            finish[job] = chosenStart + problem_.duration[job];
            timeline[chosenTeam].insert(chosenStart, finish[job]);
            schedule.makespan = max(schedule.makespan, finish[job]);
            schedule.cost += chosenCost;
            schedule.order.push_back(job);
            for (int successor : problem_.successors[job]) {
                if (problem_.eligible[successor] && --remaining[successor] == 0) {
                    ready.push({rank[successor], successor});
                }
            }
        }
        return schedule;
    }

private:
    const Problem& problem_;
    mt19937& random_;
};


// Print an incumbent between markers so the benchmark can recover it if the process is
// stopped. Enabled by the SCHEDULING_PROGRESS environment variable.
inline void checkpoint(const Schedule& schedule) {
    if (!getenv("SCHEDULING_PROGRESS")) return;
    cerr << "SCHEDULE_BEGIN\n";
    schedule.write(cerr);
    cerr << "SCHEDULE_END\n" << flush;
}

// Search stopping rule: `seconds` after construction (when positive) or the absolute
// CLOCK_MONOTONIC time in SCHEDULING_DEADLINE, whichever comes first.
class SearchClock {
public:
    explicit SearchClock(double seconds)
        : seconds_(seconds), started_(chrono::steady_clock::now()) {
        if (const char* value = getenv("SCHEDULING_DEADLINE")) deadline_ = stod(value);
    }

    bool expired() const {
        if (deadline_ > 0) {
            timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            if (now.tv_sec + now.tv_nsec * 1e-9 >= deadline_) return true;
        }
        return seconds_ > 0 && elapsed() >= seconds_;
    }

    // Fraction of the budget used: by time when timed, otherwise by iteration count.
    double progress(int iteration, int iterations) const {
        return seconds_ > 0 ? min(1.0, elapsed() / seconds_)
                            : double(iteration) / max(1, iterations);
    }

private:
    double seconds_;
    double deadline_ = 0;
    chrono::steady_clock::time_point started_;

    double elapsed() const {
        return chrono::duration<double>(chrono::steady_clock::now() - started_).count();
    }
};

// Reassign jobs to cheaper teams without moving any other job and without increasing the
// makespan: each job may move anywhere inside its precedence window on the cheaper team.
inline void improveCost(const Problem& problem, Schedule& schedule) {
    const int n = problem.jobCount;
    vector<Timeline> timeline(problem.teamCount);
    for (int job : schedule.order) {
        timeline[schedule.team[job]].insert(schedule.start[job],
                                            schedule.start[job] + problem.duration[job]);
    }
    vector<Cost> cost(n, 0);
    for (int job : schedule.order) cost[job] = problem.optionCost(job, schedule.team[job]);
    for (bool changed = true; changed;) {
        changed = false;
        for (int job : schedule.order) {
            const Time length = problem.duration[job];
            Time earliest = 0, latest = schedule.makespan;
            for (int predecessor : problem.predecessors[job]) {
                earliest = max(earliest, schedule.start[predecessor] + problem.duration[predecessor]);
            }
            for (int successor : problem.successors[job]) {
                if (problem.eligible[successor]) latest = min(latest, schedule.start[successor]);
            }
            for (const auto& option : problem.options[job]) {
                if (option.cost >= cost[job]) break;  // options are sorted by cost
                const Time start = timeline[option.team].earliestFit(
                    max(earliest, problem.release[option.team]), length);
                if (start + length > latest) continue;
                timeline[schedule.team[job]].erase(schedule.start[job]);
                timeline[option.team].insert(start, start + length);
                schedule.cost += option.cost - cost[job];
                cost[job] = option.cost;
                schedule.team[job] = option.team;
                schedule.start[job] = start;
                changed = true;
                break;
            }
        }
    }
    schedule.makespan = 0;
    for (int job : schedule.order) {
        schedule.makespan = max(schedule.makespan, schedule.start[job] + problem.duration[job]);
    }
}

// Track the best schedule. Candidates that tie or beat the best makespan are compared after
// cost polishing; the polished copy never feeds back into the search state, because its
// cheaper team choices would steer later decodes towards longer makespans.
inline bool updateBest(const Problem& problem, const Schedule& candidate, Schedule& best) {
    if (candidate.makespan > best.makespan) return false;
    Schedule polished = candidate;
    improveCost(problem, polished);
    if (!polished.betterThan(best)) return false;
    best = move(polished);
    checkpoint(best);
    return true;
}

// Simulated-annealing acceptance shared by SA and ALNS, called for candidates that are not
// lexicographically better than the current schedule. A longer makespan is accepted with a
// temperature falling linearly from 5% of the best makespan to 0.01, and never once the best
// makespan reaches the lower bound. An equal makespan is always accepted: these plateau moves
// diversify the search, while cost is minimized by polishing every best candidate
// (`updateBest`). Measured on the stress suite, rejecting costlier plateau moves gave longer
// makespans.
inline bool acceptWorse(const Schedule& candidate, const Schedule& current, const Schedule& best,
                        double progress, Time makespanBound, mt19937& random) {
    if (candidate.makespan == current.makespan) return true;
    if (best.makespan <= makespanBound) return false;
    const double temperature = max(0.01, best.makespan * 0.05 * (1.0 - progress));
    const double delta = double(candidate.makespan) - double(current.makespan);
    return uniform_real_distribution<double>(0, 1)(random) < exp(-delta / temperature);
}

} // namespace scheduling

#endif // PROJECT_SCHEDULING_HPP
