/*
 * Main authors:
 *    Gonzalo Hernandez 
 *    <gonzalohernandez@hotmail.com>
 *    <gonzalohernandez@udenar.edu.co>
 *
 * This file is part of SONAR-CP (a A Higher-Order SAT Solver)
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License,
 * v. 2.0. If a copy of the MPL was not distributed with this file, You can get
 * one at https://mozilla.org/MPL/2.0/.
 * 
 *-----------------------------------------------------------------------------
 */
#pragma once

#include <cassert>
#include <cstdlib>
#include <new>

template <class T>
class Vec {
	uint32_t sz;
	uint32_t cap;
	T* data;

public:
	// Constructors:
	Vec() : sz(0), cap(0), data(nullptr) {}
	Vec(uint32_t _sz) : sz(_sz), cap(sz) {
		data = sz != 0 ? (T*)malloc(cap * sizeof(T)) : nullptr;
		for (uint32_t i = 0; i < sz; i++) {
			new (&data[i]) T();
		}
	}
	Vec(uint32_t _sz, const T& pad) : sz(_sz), cap(sz) {
		data = sz != 0 ? (T*)malloc(cap * sizeof(T)) : nullptr;
		for (uint32_t i = 0; i < sz; i++) {
			new (&data[i]) T(pad);
		}
	}
	template <class U>
	Vec(Vec<U>& other) : sz(other.size()), cap(sz) {
		assert(sizeof(U) == sizeof(T));
		data = (T*)malloc(cap * sizeof(T));
		for (uint32_t i = 0; i < sz; i++) {
			new (&data[i]) T(other[i]);
		}
		//		for (int i = 0; i < sz; i++) data[i] = other[i];
	}

	~Vec() {
		for (uint32_t i = 0; i < sz; i++) {
			data[i].~T();
		}
		if (data) {
			free(data);
		}
		data = nullptr;
	}

	// Size operations:
	bool empty() const {return sz == 0; }
	uint32_t size() const { return sz; }
	uint32_t& _size() { return sz; }
	uint32_t capacity() const { return cap; }
	void resize(uint32_t nelems) {
		assert(nelems <= sz);
		for (uint32_t i = nelems; i < sz; i++) {
			data[i].~T();
		}
		sz = nelems;
	}
	void shrink(uint32_t nelems) {
		assert(nelems <= sz);
		resize(sz - nelems);
	}
	void pop() { data[--sz].~T(); }

	// Stack interface:
	void push() {
		if (sz == cap) {
			cap = cap <= 1 ? 2 : (cap * 3 + 1) >> 1;
			data = (T*)realloc((char*)data, cap * sizeof(T));
		}
		new (&data[sz++]) T();
	}
	void push(const T& elem) {
		if (sz == cap) {
			cap = cap <= 1 ? 2 : (cap * 3 + 1) >> 1;
			data = (T*)realloc((char*)data, cap * sizeof(T));
		}
		new (&data[sz++]) T(elem);
	}

	const T& last() const { return data[sz - 1]; }
	T& last() { return data[sz - 1]; }

	// Vector interface:
	const T& operator[](uint32_t index) const { return data[index]; }
	T& operator[](uint32_t index) { return data[index]; }

	// Raw access to data
	T* release() {
		T* ret = data;
		data = nullptr;
		sz = 0;
		cap = 0;
		return ret;
	}
	// operator T*() { return data; }

	T* getRaw() { return data; }
	T* begin() { return data; }
	T* end() { return data + sz; }

	const T* getRaw() const { return data; }
	const T* begin() const { return data; }
	const T* end() const { return data + sz; }

	// Duplicatation (preferred instead):
	void copyTo(Vec<T>& copy) const {
		copy.clear();
		copy.growTo(sz);
		for (uint32_t i = 0; i < sz; i++) {
			new (&copy[i]) T(data[i]);
		}
	}
	void moveTo(Vec<T>& dest) {
		dest.clear(true);
		dest.data = data;
		dest.sz = sz;
		dest.cap = cap;
		data = nullptr;
		sz = 0;
		cap = 0;
	}

	void reserve(uint32_t size) {
		if (size > cap) {
			if (cap == 0) {
				cap = (size > 2) ? size : 2;
			} else {
				do {
					cap = (cap * 3 + 1) >> 1;
				} while (cap < size);
			}
			data = (T*)realloc((char*)data, cap * sizeof(T));
		}
	}

	void growTo(uint32_t size) {
		if (size <= sz) {
			return;
		}
		reserve(size);
		for (uint32_t i = sz; i < size; i++) {
			new (&data[i]) T();
		}
		sz = size;
	}

	void growTo(uint32_t size, const T& pad) {
		if (size <= sz) {
			return;
		}
		reserve(size);
		for (uint32_t i = sz; i < size; i++) {
			new (&data[i]) T(pad);
		}
		sz = size;
	}

	void growBy(uint32_t extra, const T& pad = T()) { growTo(sz + extra, pad); }

	void clear(bool dealloc = false) {
		if (!data) {
			return;
		}
		for (uint32_t i = 0; i < sz; i++) {
			data[i].~T();
		}
		sz = 0;
		if (dealloc) {
			cap = 0;
			free(data);
			data = nullptr;
		}
	}

	void remove(const T& t) {
		uint32_t j;
		for (j = 0; j < sz && data[j] != t; j++) {
			;
		}
		if (j < sz) {
			data[j] = last();
			pop();
		}
	}
};
