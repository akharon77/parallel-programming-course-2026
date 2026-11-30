#include <algorithm>
#include <chrono>
#include <cstddef>
#include <iostream>
#include <string_view>
#include <vector>

#include "stage1_common.hpp"
#include "task_pool.hpp"

using namespace stage1;

const flight_index *current_index = nullptr;
int32_t current_from = 0;
int32_t current_to = 0;
task_pool *current_pool = nullptr;
std::vector<search_result> *current_results = nullptr;
size_t global_chunk_size = 64;

void search_third_range(const flight_data &first, int32_t first_id,
                        const flight_data &second, int32_t second_id,
                        flight_iterator begin, flight_iterator end,
                        size_t worker) {
  search_result &result = (*current_results)[worker];
  for (auto third_it = begin; third_it != end; ++third_it) {
    const flight_data &third = current_index->flights[third_it->id];
    ++result.count;
    add_route(result.top,
              {first.base_price + second.base_price + third.base_price,
               third.arr - first.dep, first_id, second_id, third_it->id});
  }
}

void search_second_range(const flight_data &first, int32_t first_id,
                         flight_iterator begin, flight_iterator end,
                         size_t worker) {
  for (auto second_it = begin; second_it != end; ++second_it) {
    const flight_data second = current_index->flights[second_it->id];
    search_result &result = (*current_results)[worker];

    if (second.to == current_from || second.to == first.to) {
      continue;
    }

    if (second.to == current_to) {
      ++result.count;
      add_route(result.top, {first.base_price + second.base_price,
                             second.arr - first.dep, first_id, second_it->id});
      continue;
    }

    const auto &by_origin = current_index->flights_between[current_to];
    const auto third_flights = by_origin.find(second.to);
    if (third_flights == by_origin.end()) {
      continue;
    }

    const auto third_range = departure_range(third_flights->second,
                                             second.arr + 60, second.arr + 361);
    if (third_range.first == third_range.second) {
      continue;
    }

    const int32_t second_id = second_it->id;
    current_pool->submit([first, first_id, second, second_id,
                          third_range](size_t current_worker) {
      search_third_range(first, first_id, second, second_id, third_range.first,
                         third_range.second, current_worker);
    });
  }
}

void search_first_range(flight_iterator begin, flight_iterator end,
                        size_t worker) {
  for (auto first_it = begin; first_it != end; ++first_it) {
    const flight_data first = current_index->flights[first_it->id];
    search_result &result = (*current_results)[worker];

    if (first.to == current_to) {
      ++result.count;
      add_route(result.top,
                {first.base_price, first.arr - first.dep, first_it->id});
      continue;
    }

    if (first.to == current_from) {
      continue;
    }

    const auto second_range = departure_range(
        current_index->flights_from[first.to], first.arr + 60, first.arr + 361);
    const int32_t first_id = first_it->id;
    for (auto begin = second_range.first; begin != second_range.second;) {
      const auto end =
          begin + std::min<std::ptrdiff_t>(global_chunk_size,
                                           second_range.second - begin);
      current_pool->submit(
          [first, first_id, begin, end](size_t current_worker) {
            search_second_range(first, first_id, begin, end, current_worker);
          });
      begin = end;
    }
  }
}

std::vector<uint64_t> worker_counts;

search_result search_routes(const flight_index &index, const query &q,
                            size_t thread_count, size_t chunk_size) {
  worker_counts.assign(thread_count, 0);
  global_chunk_size = chunk_size;
  current_from = airport_id(index, q.from);
  current_to = airport_id(index, q.to);
  const auto first_range = departure_range(index.flights_from[current_from],
                                           q.day * 1440, (q.day + 1) * 1440);

  if (first_range.first == first_range.second) {
    return {};
  }

  std::vector<search_result> partial_results(thread_count);
  task_pool pool(thread_count);
  current_index = &index;
  current_results = &partial_results;
  current_pool = &pool;

  for (auto first_it = first_range.first; first_it != first_range.second;
       ++first_it) {
    pool.submit([first_it](size_t worker) {
      search_first_range(first_it, first_it + 1, worker);
    });
  }

  pool.wait();
  current_index = nullptr;
  current_results = nullptr;
  current_pool = nullptr;

  search_result result;
  for (size_t worker = 0; worker < thread_count; ++worker) {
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

    } else if (argument == "--chunk") {
      options.chunk_size = parse_positive(argv[++i]);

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
          search_routes(index, q, options.thread_count, options.chunk_size);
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
