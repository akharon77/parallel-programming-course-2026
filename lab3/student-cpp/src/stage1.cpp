#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_map>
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

struct indexed_flight {
  int32_t id;  ///< index in schedule
  int32_t dep; ///< departure time in minutes
};

struct flight_index {
  std::unordered_map<std::string, int32_t> airport_ids_by_code;
  std::vector<std::vector<indexed_flight>> flights_from;
  size_t flight_count = 0;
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
  index.flights_from.resize(schedule.n_airports);

  for (int32_t airport_id = 0; airport_id < schedule.n_airports; ++airport_id) {
    auto code = schedule.airport_code(airport_id);
    index.airport_ids_by_code[code] = airport_id;
  }
}

void build_flights_from(const lab3::schedule &schedule, flight_index &index) {
  for (int32_t flight_id = 0; flight_id < schedule.n_flights; ++flight_id) {
    const lab3::flight flight = schedule.get(flight_id);
    const auto airport = index.airport_ids_by_code.find(flight.from);
    if (airport == index.airport_ids_by_code.end()) {
      throw std::runtime_error("unknown departure airport " + flight.from);
    }

    const int32_t airport_id = airport->second;
    index.flights_from[airport_id].push_back({flight_id, flight.dep});
  }

  index.flight_count = schedule.n_flights;

  for (auto &flights : index.flights_from) {
    std::sort(flights.begin(), flights.end(),
              [](const indexed_flight &a, const indexed_flight &b) {
                return a.dep < b.dep || (a.dep == b.dep && a.id < b.id);
              });
  }
}

flight_index build_flight_index(const lab3::schedule &schedule) {
  flight_index index;

  build_airports_ids(schedule, index);
  build_flights_from(schedule, index);

  return index;
}

size_t count_direct_flights(const lab3::schedule &schedule,
                            const flight_index &index, const query &q) {
  const auto airport = index.airport_ids_by_code.find(q.from);
  if (airport == index.airport_ids_by_code.end()) {
    throw std::runtime_error("unknown departure airport " + q.from);
  }

  const int32_t airport_id = airport->second;
  const auto &flights = index.flights_from[airport_id];

  const int32_t day_begin_mins = q.day * 1440;
  const int32_t day_end_mins = day_begin_mins + 1440;

  const auto comp = [](const indexed_flight &flight, int32_t minute) {
    return flight.dep < minute;
  };

  const auto first =
      std::lower_bound(flights.begin(), flights.end(), day_begin_mins, comp);
  const auto last =
      std::lower_bound(flights.begin(), flights.end(), day_end_mins, comp);

  size_t count = 0;
  for (auto it = first; it != last; ++it) {
    if (schedule.get(it->id).to == q.to) {
      ++count;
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

    std::cout << "queries: " << queries.size() << std::endl;
    for (size_t i = 0; i < queries.size(); ++i) {
      const query &q = queries[i];
      std::cout << "Q" << i + 1 << ' ' << q.from << ' ' << q.to << ' ' << q.day
                << " direct=" << count_direct_flights(schedule, index, q)
                << std::endl;
    }
  } catch (const std::exception &e) {
    std::cerr << "error: " << e.what() << '\n';
    return failure_exit_code;
  }
}
