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


// Priority order by remaining path length: b_i = d_i + max over eligible successors of b_j.
inline vector<int> criticalPathOrder(const Problem& problem) {
    vector<int> order = problem.topologicalOrder;
    vector<Time> remaining(problem.jobCount, 0);
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        Time longestSuccessor = 0;
        for (int successor : problem.successors[*it]) {
            if (problem.eligible[successor]) {
                longestSuccessor = max(longestSuccessor, remaining[successor]);
            }
        }
        remaining[*it] = problem.duration[*it] + longestSuccessor;
    }
    stable_sort(order.begin(), order.end(),
                [&](int a, int b) { return remaining[a] > remaining[b]; });
    return order;
}

// One critical chain of a decoded schedule, in time order. It starts at a job whose start is
// set by a team release or an idle gap and ends at a job finishing at the makespan; each link
// is tight (the previous job finishes exactly when the next starts). `teamLink[i]` is true
// when jobs[i - 1] is the previous job on the same team as jobs[i], i.e. a swappable pair.
// Ties between tight links and between jobs ending at the makespan are broken at random.
struct CriticalChain {
    vector<int> jobs;
    vector<bool> teamLink;
};

inline CriticalChain criticalChain(const Problem& problem, const Schedule& schedule,
                                   mt19937& random) {
    CriticalChain chain;
    if (schedule.order.empty()) return chain;
    const int n = problem.jobCount;
    auto finish = [&](int job) { return schedule.start[job] + problem.duration[job]; };
    vector<vector<int>> onTeam(problem.teamCount);
    for (int job : schedule.order) onTeam[schedule.team[job]].push_back(job);
    vector<int> teamPrevious(n, -1);
    for (auto& jobs : onTeam) {
        sort(jobs.begin(), jobs.end(),
             [&](int a, int b) { return schedule.start[a] < schedule.start[b]; });
        for (size_t i = 1; i < jobs.size(); ++i) teamPrevious[jobs[i]] = jobs[i - 1];
    }
    vector<int> last;
    for (int job : schedule.order) {
        if (finish(job) == schedule.makespan) last.push_back(job);
    }
    int job = last[random() % last.size()];
    vector<pair<int, bool>> reversed;  // (job, linked to its chain predecessor by team)
    while (true) {
        vector<pair<int, bool>> links;
        for (int predecessor : problem.predecessors[job]) {
            if (finish(predecessor) == schedule.start[job]) links.push_back({predecessor, false});
        }
        const int previous = teamPrevious[job];
        if (previous >= 0 && finish(previous) == schedule.start[job]) links.push_back({previous, true});
        if (links.empty()) {
            reversed.push_back({job, false});
            break;
        }
        const auto link = links[random() % links.size()];
        reversed.push_back({job, link.second});
        job = link.first;
    }
    for (auto it = reversed.rbegin(); it != reversed.rend(); ++it) {
        chain.jobs.push_back(it->first);
        chain.teamLink.push_back(it->second);
    }
    return chain;
}

// A local move on a decoded schedule: give `job` the team `other`, or (swap) exchange the
// priorities of `job` and `other` in the decode order. Other jobs keep their team.
struct Move {
    int job, other;
    bool swap;
};

inline Schedule applyMove(ScheduleDecoder& decoder, const Schedule& schedule, const Move& move) {
    vector<int> order = schedule.order;
    vector<int> preferred = schedule.team;
    if (move.swap) {
        iter_swap(find(order.begin(), order.end(), move.job),
                  find(order.begin(), order.end(), move.other));
    } else {
        preferred[move.job] = move.other;
    }
    return decoder.decode(order, preferred);
}

// All critical moves of one critical chain: each critical job to each other team, and each
// pair of consecutive critical jobs on the same team swapped.
inline vector<Move> criticalMoves(const Problem& problem, const Schedule& schedule,
                                  mt19937& random) {
    const auto chain = criticalChain(problem, schedule, random);
    vector<Move> moves;
    for (size_t i = 0; i < chain.jobs.size(); ++i) {
        const int job = chain.jobs[i];
        for (const auto& option : problem.options[job]) {
            if (option.team != schedule.team[job]) moves.push_back({job, option.team, false});
        }
        if (chain.teamLink[i]) moves.push_back({chain.jobs[i - 1], job, true});
    }
    return moves;
}

// One random critical move without listing them all: a random critical job, then either a
// swap with its same-team chain predecessor or a random other team. False if none exists.
inline bool randomCriticalMove(const Problem& problem, const Schedule& schedule,
                               mt19937& random, Move& move) {
    const auto chain = criticalChain(problem, schedule, random);
    for (int attempt = 0; attempt < 4 && !chain.jobs.empty(); ++attempt) {
        const size_t i = random() % chain.jobs.size();
        const int job = chain.jobs[i];
        const int teams = static_cast<int>(problem.options[job].size()) - 1;
        const int choices = teams + (chain.teamLink[i] ? 1 : 0);
        if (choices == 0) continue;
        const int pick = static_cast<int>(random() % choices);
        if (pick == teams) {
            move = {chain.jobs[i - 1], job, true};
            return true;
        }
        int seen = 0;
        for (const auto& option : problem.options[job]) {
            if (option.team == schedule.team[job]) continue;
            if (seen++ == pick) {
                move = {job, option.team, false};
                return true;
            }
        }
    }
    return false;
}

// A random job (critical or not) to a random strictly cheaper team. False if the sampled job
// already has its cheapest team. Matters once the makespan cannot drop further.
inline bool cheaperTeamMove(const Problem& problem, const Schedule& schedule, mt19937& random,
                            Move& move) {
    const int job = schedule.order[random() % schedule.order.size()];
    const auto& options = problem.options[job];  // sorted by cost
    const Cost cost = problem.optionCost(job, schedule.team[job]);
    int cheaper = 0;
    while (cheaper < static_cast<int>(options.size()) && options[cheaper].cost < cost) ++cheaper;
    if (cheaper == 0) return false;
    move = {job, options[random() % cheaper].team, false};
    return true;
}

// Starting point for SA and ALNS: the better of the greedy schedule (topological order) and
// the critical-path priority schedule, both decoded with earliest-finish team choice.
inline Schedule initialSchedule(const Problem& problem, ScheduleDecoder& decoder) {
    const vector<int> anyTeam(problem.jobCount, -1);
    Schedule greedy = decoder.decode(problem.topologicalOrder, anyTeam);
    Schedule critical = decoder.decode(criticalPathOrder(problem), anyTeam);
    return critical.betterThan(greedy) ? critical : greedy;
}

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
