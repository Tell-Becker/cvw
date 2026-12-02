#include <stdint.h>
#include <stdio.h>

static inline uint64_t xqmac8_execute(uint64_t accumulator,
                                      uint64_t packed_left,
                                      uint64_t packed_right)
{
    __asm__ volatile (
        ".insn r 0x0b, 0, 0, %0, %1, %2"
        : "+r"(accumulator)
        : "r"(packed_left), "r"(packed_right));
    return accumulator;
}

static int32_t signed_byte(uint64_t packed, unsigned lane)
{
    uint32_t byte = (uint32_t)((packed >> (lane * 8U)) & UINT64_C(0xff));
    return byte < 128U ? (int32_t)byte : (int32_t)byte - 256;
}

static uint64_t xqmac8_reference(uint64_t accumulator,
                                uint64_t packed_left,
                                uint64_t packed_right)
{
    int64_t dot_product = 0;

    for (unsigned lane = 0; lane < 8; lane++) {
        dot_product += (int64_t)signed_byte(packed_left, lane) *
                       signed_byte(packed_right, lane);
    }

    return accumulator + (uint64_t)dot_product;
}

static uint64_t next_random(uint64_t *state)
{
    *state ^= *state << 13;
    *state ^= *state >> 7;
    *state ^= *state << 17;
    return *state;
}

static int check_accumulator_forwarding(void)
{
    const uint64_t packed_left = UINT64_C(0x807f0102fe03fd04);
    const uint64_t packed_right = UINT64_C(0x7f80ff02fd04fe03);
    register uint64_t accumulator;
    uint64_t actual;
    uint64_t expected;

    __asm__ volatile (
        "addi %0, zero, 11\n\t"
        ".insn r 0x0b, 0, 0, %0, %1, %2"
        : "=&r"(accumulator)
        : "r"(packed_left), "r"(packed_right));
    actual = accumulator;
    expected = xqmac8_reference(11, packed_left, packed_right);
    if (actual != expected) {
        printf("FAIL ALU-to-Xqmac accumulator forwarding\n\r");
        return 1;
    }

    static volatile uint64_t loaded_accumulator = UINT64_C(0x123456789abcdef0);
    expected = xqmac8_reference(loaded_accumulator, packed_left, packed_right);
    __asm__ volatile (
        "ld %0, 0(%3)\n\t"
        ".insn r 0x0b, 0, 0, %0, %1, %2"
        : "=&r"(accumulator)
        : "r"(packed_left), "r"(packed_right), "r"(&loaded_accumulator)
        : "memory");
    actual = accumulator;
    if (actual != expected) {
        printf("FAIL load-to-Xqmac: expected 0x%016lx, got 0x%016lx\n\r",
               (unsigned long)expected, (unsigned long)actual);
        return 1;
    }
    return 0;
}

static int check_case(uint64_t accumulator, uint64_t packed_left,
                     uint64_t packed_right, unsigned index)
{
    uint64_t actual = xqmac8_execute(accumulator, packed_left, packed_right);
    uint64_t expected =
        xqmac8_reference(accumulator, packed_left, packed_right);

    if (actual != expected) {
        printf("FAIL case %u: expected 0x%016lx, got 0x%016lx\n\r",
               index, (unsigned long)expected, (unsigned long)actual);
        return 1;
    }
    return 0;
}

int main(void)
{
    const uint64_t all_ones = UINT64_C(0x0101010101010101);
    const uint64_t all_min = UINT64_C(0x8080808080808080);
    uint64_t random_state = UINT64_C(0x1d3a5b79c2468ace);
    unsigned failures = 0;

    failures += check_accumulator_forwarding();
    failures += check_case(0, all_ones, all_ones, 0);
    failures += check_case(17, all_min, all_min, 1);
    failures += check_case(UINT64_MAX - 2, all_ones, all_ones, 2);
    failures += check_case(UINT64_C(0x123456789abcdef0),
                           UINT64_C(0x807f0102fe03fd04),
                           UINT64_C(0x7f80ff02fd04fe03), 3);

    for (unsigned i = 0; i < 512; i++) {
        uint64_t accumulator = next_random(&random_state);
        uint64_t packed_left = next_random(&random_state);
        uint64_t packed_right = next_random(&random_state);
        failures += check_case(accumulator, packed_left, packed_right, i + 4);
    }

    uint64_t chained = UINT64_C(0x100000000);
    uint64_t expected = chained;
    for (unsigned i = 0; i < 16; i++) {
        uint64_t left = next_random(&random_state);
        uint64_t right = next_random(&random_state);
        chained = xqmac8_execute(chained, left, right);
        expected = xqmac8_reference(expected, left, right);
    }
    if (chained != expected) {
        printf("FAIL chained accumulator: expected 0x%016lx, got 0x%016lx\n\r",
               (unsigned long)expected, (unsigned long)chained);
        failures++;
    }

    if (failures != 0) {
        printf("Xqmac8 failed: %u mismatches\n\r", failures);
        return 1;
    }
    printf("Xqmac8 passed: 4 directed, 512 randomized, and 16 chained cases\n\r");
    return 0;
}
