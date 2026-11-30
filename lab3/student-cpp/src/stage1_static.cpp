#include <algorithm>
#include <chrono>
#include <iostream>
#include <iterator>
#include <string_view>
#include <thread>
#include <vector>

#include "stage1_common.hpp"

using namespace stage1;

void search_third_range(const flight_index &index, const flight_data &first,
                        int32_t first_id, const flight_data &second,
                        int32_t second_id, flight_iterator begin,
                        flight_iterator end, search_result &result) {
  for (auto third_it = begin; third_it != end; ++third_it) {
    const flight_data &third = index.flights[third_it->id];
    ++result.count;
    add_route(result.top,
              {first.base_price + second.base_price + third.base_price,
               third.arr - first.dep, first_id, second_id, third_it->id});
  }
}

void search_second_range(const flight_index &index, int32_t from, int32_t to,
                         const flight_data &first, int32_t first_id,
                         flight_iterator begin, flight_iterator end,
                         search_result &result) {
  for (auto second_it = begin; second_it != end; ++second_it) {
    const flight_data &second = index.flights[second_it->id];

    if (second.to == from || second.to == first.to) {
      continue;
    }

    if (second.to == to) {
      ++result.count;
      add_route(result.top, {first.base_price + second.base_price,
                             second.arr - first.dep, first_id, second_it->id});
      continue;
    }

    const auto &by_origin = index.flights_between[to];
    const auto third_flights = by_origin.find(second.to);
    if (third_flights == by_origin.end()) {
      continue;
    }

    const auto third_range = departure_range(third_flights->second,
                                             second.arr + 60, second.arr + 361);
    search_third_range(index, first, first_id, second, second_it->id,
                       third_range.first, third_range.second, result);
  }
}

search_result search_first_range(const flight_index &index, int32_t from,
                                 int32_t to, flight_iterator begin,
                                 flight_iterator end) {
  search_result result;

  for (auto first_it = begin; first_it != end; ++first_it) {
    const flight_data &first = index.flights[first_it->id];

    if (first.to == to) {
      ++result.count;
      add_route(result.top,
                {first.base_price, first.arr - first.dep, first_it->id});
      continue;
    }

    if (first.to == from) {
      continue;
    }

    const auto second_range = departure_range(index.flights_from[first.to],
                                              first.arr + 60, first.arr + 361);
    search_second_range(index, from, to, first, first_it->id,
                        second_range.first, second_range.second, result);
  }

  return result;
}

std::vector<uint64_t> worker_counts;

search_result search_routes(const flight_index &index, const query &q,
                            size_t thread_count) {
  const int32_t from = airport_id(index, q.from);
  const int32_t to = airport_id(index, q.to);
  const auto first_range = departure_range(index.flights_from[from],
                                           q.day * 1440, (q.day + 1) * 1440);
  const size_t flight_count =
      std::distance(first_range.first, first_range.second);
  const size_t worker_count = std::min(thread_count, flight_count);

  if (worker_count == 0) {
    worker_counts.clear();
    return {};
  }

  if (worker_count == 1) {
    search_result result = search_first_range(
        index, from, to, first_range.first, first_range.second);
    worker_counts = {result.count};
    return result;
  }

  std::vector<search_result> partial_results(worker_count);
  std::vector<std::thread> workers;
  workers.reserve(worker_count);

  for (size_t worker = 0; worker < worker_count; ++worker) {
    const auto begin = first_range.first + flight_count * worker / worker_count;
    const auto end =
        first_range.first + flight_count * (worker + 1) / worker_count;

    workers.emplace_back([&, worker, begin, end] {
      partial_results[worker] = search_first_range(index, from, to, begin, end);
    });
  }

  for (auto &worker : workers) {
    worker.join();
  }

  search_result result;
  worker_counts.resize(worker_count);
  for (size_t worker = 0; worker < worker_count; ++worker) {
    worker_counts[worker] = partial_results[worker].count;
    merge_result(result, partial_results[worker]);
  }

  return result;
}

program_options parse_arguments(int argc, const char *argv[]) {
  program_options options;
  int positional_count = 0;

  for (int i = 1; i < argc; ++i) {
    const std::string_view argument = argv[i];
    if (argument == "--queries") {
      options.query_numbers = parse_query_numbers(argv[++i]);

    } else if (argument == "--threads") {
      options.thread_count = parse_positive(argv[++i]);

    } else if (argument == "--stats") {
      options.show_worker_stats = true;

    } else if (positional_count == 0) {
      options.schedule_path = argument;
      ++positional_count;

    } else if (positional_count == 1) {
      options.queries_path = argument;
      ++positional_count;
    }
  }

  return options;
}

int main(int argc, const char *argv[]) {
  try {
    const auto options = parse_arguments(argc, argv);
    const auto schedule = lab3::schedule::open(options.schedule_path);
    const auto queries = load_queries(options.queries_path);
    const auto index = build_flight_index(schedule);
    const auto selected = select_queries(options.query_numbers, queries.size());

    for (size_t i : selected) {
      const query &q = queries[i];
      const auto started = std::chrono::steady_clock::now();
      const search_result result =
          search_routes(index, q, options.thread_count);
      const auto finished = std::chrono::steady_clock::now();
      const auto elapsed =
          std::chrono::duration_cast<std::chrono::milliseconds>(finished -
                                                                started);
      print_result(i, q, result, elapsed);
      if (options.show_worker_stats) {
        print_worker_stats(worker_counts);
      }
    }
  } catch (const std::exception &e) {
    std::cerr << "error: " << e.what() << '\n';
    return failure_exit_code;
  }
}
