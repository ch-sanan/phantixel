// Collects everything the checks find in one file and turns it into a risk score.
#ifndef PHANTIXEL_REPORT_H
#define PHANTIXEL_REPORT_H

#include <algorithm>
#include <string>
#include <vector>

struct Finding {
    int risk;           // 0 to 100
    std::string text;
};

class Report {
public:
    Report() : leftOut_(0) {}

    void add(int risk, const std::string& text) {
        if (findings_.size() < MOST_FINDINGS) {
            findings_.push_back(Finding{risk, text});
            return;
        }
        // A hostile file can be built to cause millions of findings, so only the worst ones are kept
        leftOut_++;
        std::vector<Finding>::iterator mildest = std::min_element(
            findings_.begin(), findings_.end(), [](const Finding& a, const Finding& b) { return a.risk < b.risk; });
        if (risk > mildest->risk) *mildest = Finding{risk, text};
    }

    // Worth showing, but no cause for concern
    void note(const std::string& text) { notes_.push_back(text); }

    // Says which test could not be run, so "nothing found" is never mistaken for "everything was checked"
    void notChecked(const std::string& text) { gaps_.push_back(text); }

    // The score is the most serious finding. Adding findings up would make a few harmless oddities look like an attack.
    int score() const {
        int worst = 0;
        for (const Finding& f : findings_) worst = std::max(worst, f.risk);
        return worst;
    }

    std::string level() const {
        int s = score();
        return s >= 70 ? "HIGH" : s >= 40 ? "MEDIUM" : s > 0 ? "LOW" : "NONE FOUND";
    }

    bool suspicious() const { return score() >= 40; }

    const std::vector<Finding>& findings() const { return findings_; }
    size_t leftOut() const { return leftOut_; }
    const std::vector<std::string>& notes() const { return notes_; }
    const std::vector<std::string>& gaps() const { return gaps_; }

private:
    static const size_t MOST_FINDINGS = 20;
    std::vector<Finding> findings_;
    size_t leftOut_;
    std::vector<std::string> notes_;
    std::vector<std::string> gaps_;
};

#endif
