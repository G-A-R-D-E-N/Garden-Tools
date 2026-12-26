#pragma once

#include <cstddef>
#include <exception>
#include <thread>
#include <vector>

namespace GardenBaker {

template <typename Worker>
void run_batch_workers(size_t p_count, const Worker &p_worker) {
	std::vector<std::exception_ptr> errors(p_count);
	{
		std::vector<std::thread> workers;
		workers.reserve(p_count);
		struct JoinWorkers {
			std::vector<std::thread> &threads;
			~JoinWorkers() {
				for (auto &thread : threads) {
					if (thread.joinable()) {
						thread.join();
					}
				}
			}
		} join{ workers };
		for (size_t i = 0; i < p_count; ++i) {
			workers.emplace_back([worker = p_worker, &errors, i]() {
				try {
					worker();
				} catch (...) {
					errors[i] = std::current_exception();
				}
			});
		}
	}
	for (const auto &error : errors) {
		if (error) {
			std::rethrow_exception(error);
		}
	}
}

}
