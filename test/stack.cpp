// Copyright IHS Markit Ltd 2017.
// Distributed under the Boost Software License, Version 1.0.
// (See accompanying file LICENSE_1_0.txt or copy at
// http://www.boost.org/LICENSE_1_0.txt)

#include <doctest/doctest.h>

import bounded;
import concurrent.stack;
import containers;
import std_module;

using namespace bounded::literal;

namespace {

TEST_CASE("concurrent_stack: int") {
	auto stack = concurrent::unbounded_stack<int>{};
	stack.emplace(0);
	stack.push(7);
	auto const first_values = stack.pop_all();
	CHECK(containers::size(first_values) == 2);
	CHECK(first_values[0] == 0);
	CHECK(first_values[1] == 7);
	stack.push(4);
	auto const second_values = stack.pop_all();
	CHECK(containers::size(second_values) == 1);
}

// Tests ranges and conversions
TEST_CASE("concurrent_stack: string") {
	auto stack = concurrent::unbounded_stack<std::string>{};
	stack.emplace("Reese");
	stack.push("Finch");
	constexpr auto array = std::array<char const *, 2>{
		"Carter", "Fusco"
	};
	stack.append(array);
	auto const values = stack.pop_all();
	auto const expected = std::array<char const *, 4>{
		"Reese", "Finch", "Carter", "Fusco"
	};
	CHECK(containers::equal(values, expected));
}


#ifndef _MSC_VER

struct copy_move_counter {
	copy_move_counter() noexcept {
		++s_default_constructed;
	}
	copy_move_counter(copy_move_counter const &) noexcept {
		++s_copy_constructed;
	}
	copy_move_counter(copy_move_counter &&) noexcept {
		++s_move_constructed;
	}
	// The assignment operators must exist, because they theoretically can get
	// called on some code paths, but in reality they cannot because we only
	// insert at the end of the vector.
	auto operator=(copy_move_counter const &) noexcept -> copy_move_counter & {
		++s_copy_assigned;
		return *this;
	}
	auto operator=(copy_move_counter &&) noexcept -> copy_move_counter & {
		++s_move_assigned;
		return *this;
	}
	
	static auto default_constructed() noexcept -> std::size_t {
		return s_default_constructed;
	}
	static auto copy_constructed() noexcept -> std::size_t {
		return s_copy_constructed;
	}
	static auto move_constructed() noexcept -> std::size_t {
		return s_move_constructed;
	}
	static auto copy_assigned() noexcept -> std::size_t {
		return s_copy_assigned;
	}
	static auto move_assigned() noexcept -> std::size_t {
		return s_move_assigned;
	}
private:
	static inline std::size_t s_default_constructed = 0;
	static inline std::size_t s_copy_constructed = 0;
	static inline std::size_t s_move_constructed = 0;
	static inline std::size_t s_copy_assigned = 0;
	static inline std::size_t s_move_assigned = 0;
};

TEST_CASE("concurrent_stack: copy move") {
	// Some of these tests will fail if the standard library implementation
	// makes unnecessary copies / moves.
	auto stack = concurrent::unbounded_stack<copy_move_counter>{};
	auto expected_default_constructed = static_cast<std::size_t>(0);
	auto expected_copy_constructed = static_cast<std::size_t>(0);
	auto expected_move_constructed = static_cast<std::size_t>(0);
	auto check_all = [&]{
		CHECK(copy_move_counter::default_constructed() == expected_default_constructed);
		CHECK(copy_move_counter::copy_constructed() == expected_copy_constructed);
		CHECK(copy_move_counter::move_constructed() == expected_move_constructed);
		CHECK(copy_move_counter::copy_assigned() == 0);
		CHECK(copy_move_counter::move_assigned() == 0);
	};

	check_all();

	stack.emplace();
	++expected_default_constructed;
	check_all();
	
	stack.pop_all();
	check_all();
	
	auto array = std::array<copy_move_counter, 3>{};
	expected_default_constructed += containers::size(array);
	check_all();

	stack.append(array);
	expected_copy_constructed += containers::size(array);
	check_all();
	
	stack.pop_all();
	check_all();

	stack.append(std::move(array));
	expected_move_constructed += containers::size(array);
	check_all();
}

#endif

auto now() {
	return std::chrono::steady_clock::now();
}
constexpr auto duration = std::chrono::milliseconds(100);

TEST_CASE("concurrent_stack: timeout") {
	auto stack = concurrent::unbounded_stack<int>{};
	auto const before_time_point = now();
	auto const values_time_point = stack.pop_all(before_time_point + duration);
	auto const after_time_point = now();
	auto const values_duration = stack.pop_all(duration);
	auto const after_duration = now();

	CHECK(after_time_point - before_time_point >= duration);
	CHECK(after_duration - after_time_point >= duration);

	CHECK(containers::is_empty(values_time_point));
	CHECK(containers::is_empty(values_duration));
	
	stack.push(0);
	auto const should_be_fast = stack.pop_all(std::chrono::hours(24 * 365));
	CHECK(containers::size(should_be_fast) == 1);
	CHECK(should_be_fast[0] == 0);
	
	auto const immediate = stack.try_pop_all();
	CHECK(containers::is_empty(immediate));
}


TEST_CASE("concurrent_stack: blocking") {
	auto stack = concurrent::unbounded_stack<int>{};
	auto const value = 6;
	auto const time_to_wake_up = now() + duration;
	auto thread = std::jthread([&]{
		std::this_thread::sleep_until(time_to_wake_up);
		stack.emplace(value);
	});
	auto const result = stack.pop_all();
	CHECK(now() >= time_to_wake_up);
	CHECK(containers::size(result) == 1);
	CHECK(containers::front(result) == value);
}

TEST_CASE("concurrent_stack: non_blocking_push never blocks") {
	auto stack = concurrent::blocking_stack<int>(0_bi);
	auto const added = stack.non_blocking_push(6);
	CHECK(!added);
}

TEST_CASE("concurrent_stack: push unblocks when stop requested") {
	auto stack = concurrent::blocking_stack<int>(0_bi);
	auto source = std::stop_source();
	auto const time_to_wake_up = now() + duration;
	auto thread = std::jthread([&]{
		std::this_thread::sleep_until(time_to_wake_up);
		source.request_stop();
	});
	auto const added = stack.push(source.get_token(), 6);
	CHECK(now() >= time_to_wake_up);
	CHECK(!added);
	CHECK(stack.size() == 0);
}

TEST_CASE("concurrent_stack: pop_one") {
	auto stack = concurrent::unbounded_stack<int>();
	stack.append(containers::array{1, 2, 3});
	CHECK(stack.pop_one() == 3);
	CHECK(stack.pop_one() == 2);
	CHECK(stack.pop_one() == 1);
	CHECK(stack.size() == 0);
}

} // namespace
