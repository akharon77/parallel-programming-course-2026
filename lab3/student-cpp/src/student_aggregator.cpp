// Your stage 2 solution. Run: ./run.sh --impl student --rate 100
#include <boost/asio/post.hpp>
#include <boost/asio/thread_pool.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <unordered_map>
#include <utility>

#include "aggregator.hpp"
#include "src/airline_client.hpp"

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

class search_state {
public:
  search_state(lab3::kit &kit, std::shared_ptr<const lab3::search> s,
               std::function<void(lab3::answer)> done)
      : client_(kit.client), s_(std::move(s)), done_(std::move(done)),
        requests_(collect_requests(*s_)), pending_(requests_.size()) {}

  const std::vector<key_request> &requests() const { return requests_; }

  std::chrono::nanoseconds remaining() const {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        s_->remaining());
  }

  lab3::price_result fetch(const lab3::price_key &key) {
    return client_.get(key, s_->id, remaining());
  }

  void finish() {
    std::vector<lab3::answer::route_result> results(s_->routes.size());
    done_(lab3::answer::of(*s_, std::move(results)));
  }

  void request_finished() {
    if (pending_.fetch_sub(1) == 1) {
      finish();
    }
  }

private:
  lab3::airline_client &client_;
  std::shared_ptr<const lab3::search> s_;
  std::function<void(lab3::answer)> done_;
  std::vector<key_request> requests_;
  std::atomic<size_t> pending_;
};

class student_aggregator : public lab3::aggregator {
public:
  explicit student_aggregator(lab3::kit &k)
      : kit_(k), pool_(std::max(1, k.int_option("pool", 4))) {}

  void search(std::shared_ptr<const lab3::search> s,
              std::function<void(lab3::answer)> done) override {
    auto state =
        std::make_shared<search_state>(kit_, std::move(s), std::move(done));
    if (state->requests().empty()) {
      state->finish();
      return;
    }

    for (const auto &request : state->requests()) {
      lab3::price_key key = request.key;
      boost::asio::post(pool_, [state, key] {
        auto res = state->fetch(key);
        (void)res;

        state->request_finished();
      });
    }
  }

private:
  lab3::kit &kit_;
  boost::asio::thread_pool pool_;
};

LAB3_REGISTER("student", student_aggregator);

} // namespace
