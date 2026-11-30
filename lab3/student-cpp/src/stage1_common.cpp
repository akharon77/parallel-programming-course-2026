#include <algorithm>
#include <charconv>
#include <fstream>
#include <iostream>
#include <stdexcept>

#include "stage1_common.hpp"

namespace stage1 {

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

flight_index build_flight_index(const lab3::schedule &schedule) {
  flight_index index;
  build_airports_ids(schedule, index);
  build_flights(schedule, index);
  return index;
}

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

void merge_result(search_result &result, const search_result &part) {
  result.count += part.count;
  for (const route &candidate : part.top) {
    add_route(result.top, candidate);
  }
}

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

size_t parse_positive(std::string_view value) {
  size_t number = 0;
  std::from_chars(value.data(), value.data() + value.size(), number);
  return number;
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

void print_result(size_t query_index, const query &q,
                  const search_result &result,
                  std::chrono::milliseconds elapsed) {
  std::cout << "Q" << query_index + 1 << ' ' << q.from << ' ' << q.to << ' '
            << q.day << " count=" << result.count << " ms=" << elapsed.count()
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
}

void print_worker_stats(const std::vector<uint64_t> &worker_counts) {
  for (size_t worker = 0; worker < worker_counts.size(); ++worker) {
    std::cout << "worker " << worker << " routes=" << worker_counts[worker]
              << '\n';
  }
}

} // namespace stage1
