#include <algorithm>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "schedule.hpp"

enum error_code : int {
  failure_exit_code,
  invalid_arguments_exit_code,
};

struct query {
  std::string from;
  std::string to;
  int day;
};

struct flight_data {
  int32_t dep;
  int32_t arr;
  int32_t base_price;
  int32_t from;
  int32_t to;
};

struct indexed_flight {
  int32_t id;  ///< index in schedule
  int32_t dep; ///< departure time in minutes
};

struct flight_index {
  std::vector<flight_data> flights;
  std::unordered_map<std::string, int32_t> airport_ids_by_code;
  std::vector<std::vector<indexed_flight>> flights_from;
  std::vector<std::unordered_map<int32_t, std::vector<indexed_flight>>>
      flights_between;
};

std::vector<query> load_queries(const std::string &path) {
  std::ifstream in(path);
  if (!in) {
    throw std::runtime_error("cannot open " + path);
  }

  query q;
  std::vector<query> queries;
  while (in >> q.from >> q.to >> q.day) {
    queries.push_back(q);
  }

  if (!in.eof()) {
    throw std::runtime_error("invalid query in " + path);
  }

  return queries;
}

void build_airports_ids(const lab3::schedule &schedule, flight_index &index) {
  for (int32_t airport_id = 0; airport_id < schedule.n_airports; ++airport_id) {
    auto code = schedule.airport_code(airport_id);
    index.airport_ids_by_code[code] = airport_id;
  }
}

void sort_flights(std::vector<indexed_flight> &flights) {
  std::sort(flights.begin(), flights.end(),
            [](const indexed_flight &a, const indexed_flight &b) {
              return a.dep < b.dep || (a.dep == b.dep && a.id < b.id);
            });
}

void build_flights(const lab3::schedule &schedule, flight_index &index) {
  index.flights.resize(schedule.n_flights);

  index.flights_from.resize(schedule.n_airports);
  index.flights_between.resize(schedule.n_airports);

  for (int32_t flight_id = 0; flight_id < schedule.n_flights; ++flight_id) {
    const lab3::flight flight = schedule.get(flight_id);
    const auto from = index.airport_ids_by_code.find(flight.from);
    const auto to = index.airport_ids_by_code.find(flight.to);
    if (from == index.airport_ids_by_code.end() ||
        to == index.airport_ids_by_code.end()) {
      throw std::runtime_error("unknown airport in flight " +
                               std::to_string(flight_id));
    }

    const int32_t from_id = from->second;
    const int32_t to_id = to->second;
    index.flights[flight_id] = {flight.dep, flight.arr, flight.base_price,
                                from_id, to_id};
    index.flights_from[from_id].push_back({flight_id, flight.dep});
    index.flights_between[to_id][from_id].push_back({flight_id, flight.dep});
  }

  for (auto &flights : index.flights_from) {
    sort_flights(flights);
  }

  for (auto &by_origin : index.flights_between) {
    for (auto &entry : by_origin) {
      sort_flights(entry.second);
    }
  }
}

flight_index build_flight_index(const lab3::schedule &schedule) {
  flight_index index;

  build_airports_ids(schedule, index);
  build_flights(schedule, index);

  return index;
}

using flight_iterator = std::vector<indexed_flight>::const_iterator;

std::pair<flight_iterator, flight_iterator>
departure_range(const std::vector<indexed_flight> &flights, int32_t begin_mins,
                int32_t end_mins) {
  const auto comp = [](const indexed_flight &flight, int32_t minute) {
    return flight.dep < minute;
  };

  return {std::lower_bound(flights.begin(), flights.end(), begin_mins, comp),
          std::lower_bound(flights.begin(), flights.end(), end_mins, comp)};
}

int32_t airport_id(const flight_index &index, const std::string &code) {
  const auto airport = index.airport_ids_by_code.find(code);
  if (airport == index.airport_ids_by_code.end()) {
    throw std::runtime_error("unknown airport " + code);
  }

  return airport->second;
}

struct route {
  int32_t price;
  int32_t duration;
  int32_t first_id;
  int32_t second_id = -1;
  int32_t third_id = -1;
};

struct search_result {
  uint64_t count = 0;
  std::vector<route> top;
};

bool route_less(const route &a, const route &b) {
  if (a.price != b.price) {
    return a.price < b.price;
  }

  if (a.duration != b.duration) {
    return a.duration < b.duration;
  }

  if (a.first_id != b.first_id) {
    return a.first_id < b.first_id;
  }

  if (a.second_id != b.second_id) {
    return a.second_id < b.second_id;
  }

  return a.third_id < b.third_id;
}

void add_route(std::vector<route> &top, const route &candidate) {
  if (top.size() == 10 && !route_less(candidate, top.back())) {
    return;
  }

  const auto position =
      std::lower_bound(top.begin(), top.end(), candidate, route_less);
  top.insert(position, candidate);
  if (top.size() > 10) {
    top.pop_back();
  }
}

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

void merge_result(search_result &result, const search_result &part) {
  result.count += part.count;
  for (const route &candidate : part.top) {
    add_route(result.top, candidate);
  }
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

struct program_options {
  std::string schedule_path = "../data/schedule.bin";
  std::string queries_path = "../data/queries.txt";
  std::vector<int> query_numbers;
  size_t thread_count = 1;
  bool show_worker_stats = false;
};

std::vector<int> parse_query_numbers(std::string_view text) {
  std::vector<int> numbers;

  size_t begin = 0;
  while (begin < text.size()) {
    const size_t end = text.find(',', begin);
    const std::string_view item = text.substr(begin, end - begin);

    int number = 0;
    std::from_chars(item.data(), item.data() + item.size(), number);

    numbers.push_back(number);
    if (end == std::string_view::npos) {
      break;
    }

    begin = end + 1;
  }

  return numbers;
}

program_options parse_arguments(int argc, const char *argv[]) {
  program_options options;
  int positional_count = 0;

  for (int i = 1; i < argc; ++i) {
    const std::string_view argument = argv[i];
    if (argument == "--queries") {
      options.query_numbers = parse_query_numbers(argv[++i]);

    } else if (argument == "--threads") {
      const std::string_view value = argv[++i];
      std::from_chars(value.data(), value.data() + value.size(),
                      options.thread_count);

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

std::vector<size_t> select_queries(const std::vector<int> &query_numbers,
                                   size_t query_count) {
  std::vector<size_t> selected;

  if (query_numbers.empty()) {
    selected.reserve(query_count);
    for (size_t i = 0; i < query_count; ++i) {
      selected.push_back(i);
    }

    return selected;
  }

  for (int number : query_numbers) {
    selected.push_back(number - 1);
  }

  return selected;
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

      std::cout << "Q" << i + 1 << ' ' << q.from << ' ' << q.to << ' ' << q.day
                << " count=" << result.count << " ms=" << elapsed.count()
                << std::endl;

      for (const route &r : result.top) {
        std::cout << "  " << r.price << ' ' << r.duration << ' ' << r.first_id;
        if (r.second_id >= 0) {
          std::cout << '-' << r.second_id;
        }

        if (r.third_id >= 0) {
          std::cout << '-' << r.third_id;
        }

        std::cout << std::endl;
      }

      if (options.show_worker_stats) {
        for (size_t worker = 0; worker < worker_counts.size(); ++worker) {
          std::cout << "worker " << worker
                    << " routes=" << worker_counts[worker] << '\n';
        }
      }
    }
  } catch (const std::exception &e) {
    std::cerr << "error: " << e.what() << '\n';
    return failure_exit_code;
  }
}
