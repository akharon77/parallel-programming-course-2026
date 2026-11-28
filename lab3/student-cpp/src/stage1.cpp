#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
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
  std::vector<std::vector<indexed_flight>> flights_to;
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
  index.flights_to.resize(schedule.n_airports);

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
    index.flights_to[to_id].push_back({flight_id, flight.dep});
  }

  for (auto &flights : index.flights_from) {
    sort_flights(flights);
  }
  for (auto &flights : index.flights_to) {
    sort_flights(flights);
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

uint64_t count_routes(const flight_index &index, const query &q) {
  const int32_t from = airport_id(index, q.from);
  const int32_t to = airport_id(index, q.to);
  uint64_t count = 0;

  const auto first_range = departure_range(index.flights_from[from],
                                           q.day * 1440, (q.day + 1) * 1440);
  for (auto first_it = first_range.first; first_it != first_range.second;
       ++first_it) {
    const flight_data &first = index.flights[first_it->id];

    if (first.to == to) {
      ++count;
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
        ++count;
        continue;
      }

      const auto third_range = departure_range(
          index.flights_to[to], second.arr + 60, second.arr + 361);
      for (auto third_it = third_range.first; third_it != third_range.second;
           ++third_it) {
        if (index.flights[third_it->id].from == second.to) {
          ++count;
        }
      }
    }
  }

  return count;
}

int main(int argc, const char *argv[]) {
  if (argc > 3) {
    std::cerr << "usage: stage1 [schedule.bin] [queries.txt]" << std::endl;
    return invalid_arguments_exit_code;
  }

  const std::string schedule_path = argc > 1 ? argv[1] : "../data/schedule.bin";
  const std::string queries_path = argc > 2 ? argv[2] : "../data/queries.txt";

  try {
    const auto schedule = lab3::schedule::open(schedule_path);
    const auto queries = load_queries(queries_path);
    const auto index = build_flight_index(schedule);

    std::cout << "schedule: " << schedule.n_airports << " airports, "
              << schedule.n_airlines << " airlines, " << schedule.n_flights
              << " flights\n";

    for (size_t i = 0; i < queries.size(); ++i) {
      const query &q = queries[i];
      std::cout << "Q" << i + 1 << ' ' << q.from << ' ' << q.to << ' ' << q.day
                << " count=" << count_routes(index, q) << std::endl;
    }
  } catch (const std::exception &e) {
    std::cerr << "error: " << e.what() << '\n';
    return failure_exit_code;
  }
}
