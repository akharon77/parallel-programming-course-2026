#include <chrono>
#include <iostream>
#include <string_view>

#include "stage1_common.hpp"

using namespace stage1;

search_result search_routes(const flight_index &index, const query &q) {
  const int32_t from = airport_id(index, q.from);
  const int32_t to = airport_id(index, q.to);
  search_result result;

  const auto first_range = departure_range(index.flights_from[from],
                                           q.day * 1440, (q.day + 1) * 1440);
  for (auto first_it = first_range.first; first_it != first_range.second;
       ++first_it) {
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
    for (auto second_it = second_range.first; second_it != second_range.second;
         ++second_it) {
      const flight_data &second = index.flights[second_it->id];

      if (second.to == from || second.to == first.to) {
        continue;
      }

      if (second.to == to) {
        ++result.count;
        add_route(result.top,
                  {first.base_price + second.base_price, second.arr - first.dep,
                   first_it->id, second_it->id});
        continue;
      }

      const auto &by_origin = index.flights_between[to];
      const auto third_flights = by_origin.find(second.to);
      if (third_flights == by_origin.end()) {
        continue;
      }

      const auto third_range = departure_range(
          third_flights->second, second.arr + 60, second.arr + 361);
      for (auto third_it = third_range.first; third_it != third_range.second;
           ++third_it) {
        const flight_data &third = index.flights[third_it->id];
        ++result.count;
        add_route(result.top,
                  {first.base_price + second.base_price + third.base_price,
                   third.arr - first.dep, first_it->id, second_it->id,
                   third_it->id});
      }
    }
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
      const search_result result = search_routes(index, q);
      const auto finished = std::chrono::steady_clock::now();
      const auto elapsed =
          std::chrono::duration_cast<std::chrono::milliseconds>(finished -
                                                                started);
      print_result(i, q, result, elapsed);
    }
  } catch (const std::exception &e) {
    std::cerr << "error: " << e.what() << '\n';
    return failure_exit_code;
  }
}
