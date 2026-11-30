// Your stage 2 solution. Run: ./run.sh --impl student --rate 100
#include <boost/asio/post.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/thread_pool.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <stop_token>
#include <unordered_map>
#include <utility>

#include "aggregator.hpp"
#include "src/airline_client.hpp"

namespace {

constexpr auto deadline_reserve = std::chrono::milliseconds(5);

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
               std::function<void(lab3::answer)> done,
               boost::asio::thread_pool &pool)
      : client_(kit.client), s_(std::move(s)), done_(std::move(done)),
        requests_(collect_requests(*s_)), no_seats_(s_->routes.size(), false),
        pending_(requests_.size()), timer_(pool.get_executor()) {
    for (const auto &route : s_->routes) {
      flight_prices_.emplace_back(route.flights.size(), -1);
    }
  }

  const std::vector<key_request> &requests() const { return requests_; }

  std::chrono::nanoseconds remaining() const {
    const auto remaining =
        std::max(lab3::clock::duration::zero(),
                 s_->deadline - deadline_reserve - lab3::clock::now());
    return std::chrono::duration_cast<std::chrono::nanoseconds>(remaining);
  }

  lab3::price_result fetch(const lab3::price_key &key) {
    return client_.get(key, s_->id, remaining(), stop_.get_token());
  }

  void set_timer(const std::shared_ptr<search_state> &state) {
    timer_.expires_at(s_->deadline - deadline_reserve);
    timer_.async_wait([state](const boost::system::error_code &ec) {
      if (ec) {
        return;
      }

      state->finish();
    });
  }

  bool is_finished() {
    std::lock_guard lock(mutex_);
    return finished_;
  }

  void finish_if_expired() {
    if (lab3::clock::now() >= s_->deadline - deadline_reserve) {
      finish();
    }
  }

  void finish() {
    {
      std::lock_guard lock(mutex_);
      if (finished_) {
        return;
      }

      finished_ = true;
    }

    timer_.cancel();
    stop_.request_stop();

    std::vector<lab3::answer::route_result> results(s_->routes.size());
    {
      std::lock_guard lock(mutex_);
      for (size_t route_index = 0; route_index < s_->routes.size();
           ++route_index) {
        if (no_seats_[route_index]) {
          results[route_index] = lab3::answer::route_result::no_seats();
          continue;
        }

        int32_t total = 0;
        bool flag_all_priced = true;
        for (int32_t price : flight_prices_[route_index]) {
          if (price < 0) {
            flag_all_priced = false;
            break;
          }
          total += price;
        }

        if (flag_all_priced) {
          results[route_index] = lab3::answer::route_result::priced(total);
        }
      }
    }

    done_(lab3::answer::of(*s_, std::move(results)));
  }

  void request_finished(size_t request_index,
                        const lab3::price_result &result) {
    {
      std::lock_guard lock(mutex_);
      if (finished_) {
        return;
      }

      process_price_result_for_request(request_index, result);
      --pending_;
      if (pending_ != 0)
        return;
    }

    finish();
  }

private:
  void process_price_result_for_request(size_t request_index,
                                        const lab3::price_result &result) {
    if (!result.ok()) {
      return;
    }

    for (const auto &position : requests_[request_index].positions) {
      const auto &flight = s_->routes[position.route].flights[position.flight];
      const int32_t price = result.price_of(flight.id);

      if (price < 0) {
        no_seats_[position.route] = true;
      } else {
        flight_prices_[position.route][position.flight] = price;
      }
    }
  }

  lab3::airline_client &client_;
  std::shared_ptr<const lab3::search> s_;
  std::function<void(lab3::answer)> done_;
  std::vector<key_request> requests_;
  std::vector<std::vector<int32_t>> flight_prices_;
  std::vector<bool> no_seats_;
  std::atomic<size_t> pending_;
  boost::asio::steady_timer timer_;
  std::mutex mutex_;
  std::stop_source stop_;
  bool finished_ = false;
};

class request_scheduler {
public:
  request_scheduler(lab3::kit &kit, boost::asio::thread_pool &pool)
      : kit_(kit), pool_(pool) {}

  void submit(const std::shared_ptr<search_state> &state,
              size_t request_index) {
    if (state->is_finished()) {
      return;
    }

    const auto &key = state->requests()[request_index].key;

    {
      std::lock_guard lock(mutex_);
      auto &requests = airlines_[key.airline];
      if (requests.inflight >= static_cast<size_t>(kit_.limit(key.airline))) {
        requests.waiting.push_back({state, request_index});
        return;
      }

      ++requests.inflight;
    }

    post_task({state, request_index});
  }

private:
  struct queued_request {
    std::shared_ptr<search_state> state;
    size_t request_index;
  };

  struct airline_requests {
    size_t inflight = 0;
    std::deque<queued_request> waiting;
  };

  void request_completed(const std::string &airline) {
    queued_request next;

    {
      std::lock_guard lock(mutex_);
      auto &requests = airlines_[airline];
      --requests.inflight;
      while (!requests.waiting.empty()) {
        next = std::move(requests.waiting.front());
        requests.waiting.pop_front();
        if (next.state->is_finished()) {
          next.state.reset();
          continue;
        }

        ++requests.inflight;
        break;
      }

      if (!next.state) {
        return;
      }
    }

    post_task(std::move(next));
  }

  void post_task(queued_request next) {
    const auto state = std::move(next.state);
    const size_t request_index = next.request_index;
    const lab3::price_key key = state->requests()[request_index].key;

    boost::asio::post(pool_, [this, state, request_index, key] {
      state->finish_if_expired();

      lab3::price_result result;
      if (!state->is_finished()) {
        result = state->fetch(key);
        state->finish_if_expired();
      }

      request_completed(key.airline);

      if (result.k == lab3::price_result::kind::err && !state->is_finished()) {
        submit(state, request_index);
      } else {
        state->request_finished(request_index, result);
      }
    });
  }

  lab3::kit &kit_;
  boost::asio::thread_pool &pool_;
  std::unordered_map<std::string, airline_requests> airlines_;
  std::mutex mutex_;
};

class student_aggregator : public lab3::aggregator {
public:
  explicit student_aggregator(lab3::kit &k)
      : kit_(k), pool_(std::max(1, k.int_option("pool", 128))),
        scheduler_(kit_, pool_) {}

  ~student_aggregator() override {
    pool_.stop();
    pool_.join();
  }

  void search(std::shared_ptr<const lab3::search> s,
              std::function<void(lab3::answer)> done) override {
    auto state = std::make_shared<search_state>(kit_, std::move(s),
                                                std::move(done), pool_);
    if (state->requests().empty()) {
      state->finish();
      return;
    }

    state->set_timer(state);
    for (size_t request_index = 0; request_index < state->requests().size();
         ++request_index) {
      scheduler_.submit(state, request_index);
    }
  }

private:
  lab3::kit &kit_;
  boost::asio::thread_pool pool_;
  request_scheduler scheduler_;
};

LAB3_REGISTER("student", student_aggregator);

} // namespace
