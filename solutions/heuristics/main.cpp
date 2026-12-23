#include "../common/scheduling.hpp"

using namespace std;
using namespace scheduling;

class Scheduler {
public:
    Scheduler(const Problem& problem, unsigned seed, double seconds = 0)
        : problem_(problem), random_(seed), decoder_(problem, random_),
          unassigned_(problem.jobCount, -1), clock_(seconds),
          bound_(problem.makespanLowerBound()) {}

    Schedule solve(const string& algorithm, int iterations) {
        if (algorithm == "greedy") return greedy();
        if (algorithm == "sa") return anneal(iterations);
        if (algorithm == "tabu") return tabu(iterations);
        throw runtime_error("Unknown algorithm: " + algorithm);
    }

    Schedule greedy() {
        return decoder_.decode(problem_.topologicalOrder, unassigned_);
    }

    Schedule anneal(int iterations) {
        Schedule current = initialSchedule(problem_, decoder_);
        Schedule best = current;
        improveCost(problem_, best);
        checkpoint(best);
        for (int iteration = 0;
             iteration < iterations && !current.order.empty() && !clock_.expired(); ++iteration) {
            // Same neighborhood as tabu search, one random move per step: mostly critical
            // moves for the makespan, sometimes a cheaper-team move for the cost.
            Move step;
            const bool costStep = random_() % 4 == 0;
            if (!(costStep ? cheaperTeamMove(problem_, current, random_, step)
                           : randomCriticalMove(problem_, current, random_, step)) &&
                !(costStep ? randomCriticalMove(problem_, current, random_, step)
                           : cheaperTeamMove(problem_, current, random_, step))) {
                continue;
            }
            Schedule candidate = applyMove(decoder_, current, step);
            updateBest(problem_, candidate, best);
            if (candidate.betterThan(current) ||
                acceptWorse(candidate, current, best, clock_.progress(iteration, iterations),
                            bound_, random_)) {
                current = move(candidate);
            }
        }
        return best;
    }

    // Tabu search on the critical chain. Moves: give a critical job another team, or swap the
    // priority of two consecutive critical jobs on the same team, plus a few moves of random
    // jobs to cheaper teams for the cost objective. Each iteration decodes a
    // random sample of moves and takes the best admissible one, even if it is worse. Moved jobs
    // stay tabu for a random tenure unless the move beats the best schedule (aspiration).
    // After `stallLimit` iterations without a new best, restart from the best with a small
    // random team perturbation.
    Schedule tabu(int iterations) {
        constexpr int sampleSize = 24, costSamples = 8, stallLimit = 100;
        Schedule current = initialSchedule(problem_, decoder_);
        Schedule bestRaw = current;  // unpolished, used for aspiration and restarts
        Schedule best = current;
        improveCost(problem_, best);
        checkpoint(best);
        vector<int> tabuUntil(problem_.jobCount, -1);
        int lastImprovement = 0;
        for (int iteration = 0;
             iteration < iterations && !current.order.empty() && !clock_.expired(); ++iteration) {
            if (iteration - lastImprovement > stallLimit) {
                current = perturb(bestRaw);
                lastImprovement = iteration;
                continue;
            }
            vector<Move> moves = criticalMoves(problem_, current, random_);
            shuffle(moves.begin(), moves.end(), random_);
            if (moves.size() > sampleSize) moves.resize(sampleSize);
            for (int i = 0; i < costSamples; ++i) {
                Move cheaper;
                if (cheaperTeamMove(problem_, current, random_, cheaper)) moves.push_back(cheaper);
            }
            if (moves.empty()) {
                current = perturb(bestRaw);
                continue;
            }
            Schedule chosen;
            Move chosenMove{};
            bool found = false, chosenTabu = true;
            for (const auto& candidateMove : moves) {
                Schedule candidate = applyMove(decoder_, current, candidateMove);
                const bool isTabu = tabuUntil[candidateMove.job] > iteration ||
                                    (candidateMove.swap && tabuUntil[candidateMove.other] > iteration);
                const bool admissible = !isTabu || candidate.betterThan(bestRaw);
                // Prefer admissible moves; among the same admissibility, the better schedule.
                if (!found || (admissible && chosenTabu) ||
                    (admissible == !chosenTabu && candidate.betterThan(chosen))) {
                    chosen = move(candidate);
                    chosenMove = candidateMove;
                    chosenTabu = !admissible;
                    found = true;
                }
            }
            const int tenure = 5 + static_cast<int>(random_() % 10);
            tabuUntil[chosenMove.job] = iteration + tenure;
            if (chosenMove.swap) tabuUntil[chosenMove.other] = iteration + tenure;
            current = move(chosen);
            if (current.betterThan(bestRaw)) {
                bestRaw = current;
                lastImprovement = iteration;
            }
            if (updateBest(problem_, current, best)) lastImprovement = iteration;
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

    // Give two to four random jobs a random eligible team and re-decode.
    Schedule perturb(const Schedule& schedule) {
        vector<int> preferred = schedule.team;
        const int changes = 2 + static_cast<int>(random_() % 3);
        for (int i = 0; i < changes; ++i) {
            const int job = schedule.order[random_() % schedule.order.size()];
            const auto& options = problem_.options[job];
            preferred[job] = options[random_() % options.size()].team;
        }
        return decoder_.decode(schedule.order, preferred);
    }
};

int main(int argc, char** argv) {
    try {
        if (argc < 2 || argc > 5) {
            throw runtime_error("Usage: heuristics algorithm [iterations >= 0] [seed] [seconds > 0]");
        }
        const string algorithm = argv[1];
        const int iterations = argc > 2 ? stoi(argv[2]) : 2000;
        const unsigned seed = argc > 3 ? stoul(argv[3]) : 1;
        if (iterations < 0) {
            throw runtime_error("Iterations must be nonnegative");
        }
        const double seconds = argc > 4 ? stod(argv[4]) : 0;
        if (argc > 4 && seconds <= 0) throw runtime_error("Seconds must be positive");
        const auto problem = Problem::read(cin);
        Scheduler solver(problem, seed, seconds);
        const auto schedule = solver.solve(algorithm, iterations);
        schedule.write(cout);
        cerr << "algorithm=" << algorithm << " count=" << schedule.order.size()
                  << " makespan=" << schedule.makespan << " cost=" << schedule.cost
                  << " seed=" << seed << " iterations=" << iterations << '\n';
    } catch (const exception& error) {
        cerr << error.what() << '\n';
        return 2;
    }
    return 0;
}
