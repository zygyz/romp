#pragma once
#include <cstddef>
#include <cstdint>

void reportDataRace(void* instnAddrPrev, void* instnAddrCur, uint64_t address);
void* computeAddressRangeEnd(void* baseAddr, size_t chunkSize);
