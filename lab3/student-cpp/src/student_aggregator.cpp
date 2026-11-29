// Your stage 2 solution. Run: ./run.sh --impl student --rate 100
#include <unordered_map>
#include <utility>

#include "aggregator.hpp"

namespace {

struct flight_position {
  size_t route;
  size_t flight;
};

struct key_request {
  lab3::price_key key;
  std::vector<flight_position> positions;
};

std::vector<key_request> collect_requests(const lab3::search &s) {
  std::unordered_map<lab3::price_key, size_t> request_indices;
  std::vector<key_request> requests;

  const auto &routes = s.routes;

  for (size_t route_index = 0; route_index < routes.size(); ++route_index) {
    const auto &flights = routes[route_index].flights;
    for (size_t flight_index = 0; flight_index < flights.size();
         ++flight_index) {
      const lab3::price_key key = flights[flight_index].key();

      size_t index_of_request = 0;
      auto iter = request_indices.find(key);
      if (iter == request_indices.end()) {
        request_indices[key] = requests.size();
        index_of_request = requests.size();
        requests.push_back({key, {}});
      } else {
        index_of_request = iter->second;
      }

      requests[index_of_request].positions.push_back(
          {route_index, flight_index});
    }
  }

  return requests;
}

class student_aggregator : public lab3::aggregator {
public:
  explicit student_aggregator(lab3::kit &k) : kit_(k) {}

  void search(std::shared_ptr<const lab3::search> s,
              std::function<void(lab3::answer)> done) override {
    collect_requests(*s);
    std::vector<lab3::answer::route_result> results(s->routes.size());
    done(lab3::answer::of(*s, std::move(results)));
  }

private:
  lab3::kit &kit_;
};

LAB3_REGISTER("student", student_aggregator);

} // namespace
