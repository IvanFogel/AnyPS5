#include "prx/libSceIcu/Currency.hpp"
#include "prx/libSceIcu/Enumeration.hpp"
#include "unicode/uclean.h"
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <source_location>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

constexpr std::uint32_t AllCurrencies = 0x7fffffff;

void Require(bool value, std::source_location where = std::source_location::current()) {
    if (!value) throw std::runtime_error("currency allocation assertion at line " + std::to_string(where.line()));
}

struct Memory {
    std::size_t calls = 0;
    std::size_t allocations = 0;
    std::size_t frees = 0;
    std::size_t failAt = 0;
    std::size_t reentries = 0;
    bool reenter = false;
    bool invalid = false;
    bool installed = false;

    void Install();
    void Finish() {
        u_cleanup();
        installed = false;
        Require(allocations == frees);
    }
    ~Memory() {
        if (installed) u_cleanup();
    }
};

void* U_CALLCONV AllocateCurrency(const void* context, std::size_t size) {
    auto& memory = *static_cast<Memory*>(const_cast<void*>(context));
    if (++memory.calls == memory.failAt) return nullptr;
    if (memory.reenter) {
        std::int32_t status = 0;
        if (ucurr_unregister_nid_postfix(nullptr, &status) != 0 || status != 0) memory.invalid = true;
        ++memory.reentries;
    }
    auto* result = std::malloc(size);
    if (result) ++memory.allocations;
    return result;
}

void* U_CALLCONV ReallocateCurrency(const void* context, void* pointer, std::size_t size) {
    if (!pointer) return AllocateCurrency(context, size);
    auto& memory = *static_cast<Memory*>(const_cast<void*>(context));
    if (++memory.calls == memory.failAt) return nullptr;
    return std::realloc(pointer, size);
}

void U_CALLCONV FreeCurrency(const void* context, void* pointer) {
    auto& memory = *static_cast<Memory*>(const_cast<void*>(context));
    if (pointer) ++memory.frees;
    std::free(pointer);
}

void Memory::Install() {
    UErrorCode status = U_ZERO_ERROR;
    u_setMemoryFunctions(this, AllocateCurrency, ReallocateCurrency, FreeCurrency, &status);
    Require(status == U_ZERO_ERROR);
    installed = true;
}

void AllocationISO(std::size_t failed, std::int32_t incoming) {
    Memory memory;
    memory.failAt = failed;
    memory.Install();
    std::int32_t status = incoming;
    Require(ucurr_openISOCurrencies_nid_postfix(AllCurrencies, &status) == nullptr && status == 7);
    Require(memory.allocations == memory.frees && memory.calls == failed);
    memory.failAt = 0;
    auto* enumeration = ucurr_openISOCurrencies_nid_postfix(AllCurrencies, &status);
    Require(enumeration && status == 7);
    status = 0;
    std::int32_t length = 0;
    Require(uenum_unext_nid_postfix(enumeration, &length, &status) && length == 3 && status == 0);
    uenum_close_nid_postfix(enumeration);
    memory.Finish();
}

void AllocationRegistry() {
    Memory memory;
    std::int32_t status = 0;
    memory.Install();
    std::array<char16_t, 4> result{};
    Require(ucurr_forLocale_nid_postfix("en_US", result.data(), 4, &status) == 3 && status == 0);
    memory.reenter = true;
    const auto key = ucurr_register_nid_postfix(u"JPY", "en_US", &status);
    Require(key && status == 0 && memory.reentries > 0 && !memory.invalid);
    memory.reenter = false;
    memory.failAt = memory.calls + 1;
    Require(!ucurr_register_nid_postfix(u"CHF", "en_US", &status) && status == 7);
    memory.failAt = 0;
    status = 0;
    Require(ucurr_forLocale_nid_postfix("en_US", result.data(), 4, &status) == 3 && std::u16string_view(result.data()) == u"JPY");
    Require(ucurr_unregister_nid_postfix(key, &status) == 1);
    memory.Finish();
}

void AllocationName() {
    Memory memory;
    std::int32_t status = 0;
    memory.Install();
    std::array<char16_t, 4> result{};
    Require(ucurr_forLocale_nid_postfix("en_US", result.data(), 4, &status) == 3 && status == 0);
    memory.failAt = memory.calls + 1;
    const auto* code = u"USD";
    std::int32_t length = -99;
    std::int8_t choice = 73;
    const auto* text = ucurr_getName_nid_postfix(code, "en", 0, &choice, &length, &status);
    std::fprintf(stderr, "name allocation fallback: alias=%d length=%d status=%d choice=%d\n", text == code, length, status, choice);
    Require(text == code && length == 3 && status == -127 && choice == 0);
    memory.failAt = 0;
    memory.Finish();
}

std::size_t KeywordAllocationAttempt(std::size_t failed) {
    Memory memory;
    std::int32_t status = 0;
    memory.Install();
    std::array<char16_t, 4> currency{};
    Require(ucurr_forLocale_nid_postfix("en_US", currency.data(), 4, &status) == 3 && status == 0);
    auto* warm = ucurr_getKeywordValuesForLocale_nid_postfix("currency", "und", 1, &status);
    Require(warm && status <= 0);
    uenum_close_nid_postfix(warm);
    status = 0;
    const auto before = memory.calls;
    memory.failAt = failed ? before + failed : 0;
    std::fprintf(stderr, "keyword allocation point %zu\n", failed);
    auto* enumeration = ucurr_getKeywordValuesForLocale_nid_postfix("currency", "en_QQ", 1, &status);
    const auto calls = memory.calls - before;
    memory.failAt = 0;
    if (enumeration) {
        Require(status <= 0 && uenum_count_nid_postfix(enumeration, &status) == 2);
        uenum_close_nid_postfix(enumeration);
    } else {
        Require(status == 7);
    }
    memory.Finish();
    status = 0;
    memory.Install();
    enumeration = ucurr_getKeywordValuesForLocale_nid_postfix("currency", "en_QQ", 1, &status);
    Require(enumeration && status <= 0 && uenum_count_nid_postfix(enumeration, &status) == 2);
    std::int32_t length = -99;
    const auto* value = uenum_next_nid_postfix(enumeration, &length, &status);
    Require(value && std::string_view(value, length) == "USD" && status <= 0);
    uenum_close_nid_postfix(enumeration);
    memory.Finish();
    return calls;
}

void ColdKeywordAllocation() {
    Memory memory;
    std::int32_t status = 0;
    memory.Install();
    std::array<char16_t, 4> currency{};
    Require(ucurr_forLocale_nid_postfix("en_US", currency.data(), 4, &status) == 3 && status == 0);
    memory.failAt = memory.calls + 17;
    Require(!ucurr_getKeywordValuesForLocale_nid_postfix("currency", "en_QQ", 1, &status) && status == 7);
    memory.failAt = 0;
    memory.Finish();
    status = 0;
    memory.Install();
    auto* enumeration = ucurr_getKeywordValuesForLocale_nid_postfix("currency", "en_QQ", 1, &status);
    if (enumeration) {
        Require(status <= 0 && uenum_count_nid_postfix(enumeration, &status) == 2);
        uenum_close_nid_postfix(enumeration);
    } else {
        Require(status == 7);
    }
    memory.Finish();
}

void AllocationKeywords() {
    const auto calls = KeywordAllocationAttempt(0);
    Require(calls > 3);
    for (std::size_t failed = 1; failed <= calls + 1; ++failed) KeywordAllocationAttempt(failed);
    std::fprintf(stderr, "%zu warmed keyword allocation failure points qualified\n", calls);
}

}

int main(int argc, char** argv) {
    try {
        Require(argc == 2);
        const std::string_view mode = argv[1];
        if (mode == "cold_keyword_allocation") ColdKeywordAllocation();
        else if (mode == "allocation_keywords") AllocationKeywords();
        else if (mode == "allocation_iso_first" || mode == "allocation_iso_second") {
            const std::size_t failed = mode == "allocation_iso_first" ? 1 : 2;
            for (const std::int32_t incoming : {0, -127}) AllocationISO(failed, incoming);
        }
        else if (mode == "allocation_registry") AllocationRegistry();
        else if (mode == "allocation_name") AllocationName();
        else Require(false);
        std::fprintf(stderr, "currency %s: passed\n", argv[1]);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "currency failure: %s\n", error.what());
        return 1;
    }
}
