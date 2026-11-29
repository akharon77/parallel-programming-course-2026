// Your stage 2 solution. Run: ./run.sh --impl student --rate 100
#include <utility>

#include "aggregator.hpp"

namespace {

class student_aggregator : public lab3::aggregator {
public:
    explicit student_aggregator(lab3::kit& k) : kit_(k) {}

    void search(std::shared_ptr<const lab3::search> s, std::function<void(lab3::answer)> done) override {
        std::vector<lab3::answer::route_result> results(s->routes.size());
        done(lab3::answer::of(*s, std::move(results)));
    }

private:
    lab3::kit& kit_;
};

LAB3_REGISTER("student", student_aggregator);

}  // namespace
