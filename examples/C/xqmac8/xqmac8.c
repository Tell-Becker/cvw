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

static int32_t signed_word(uint32_t bits)
{
    int64_t value = bits < UINT32_C(0x80000000)
                        ? (int64_t)bits
                        : (int64_t)bits - INT64_C(0x100000000);
    return (int32_t)value;
}

static int8_t xrequant8_reference(int32_t accumulator,
                                  uint64_t packed_parameters)
{
    int32_t multiplier = signed_word((uint32_t)packed_parameters);
    unsigned shift = (unsigned)((packed_parameters >> 32) & UINT64_C(0x1f));
    uint8_t zero_point_bits =
        (uint8_t)((packed_parameters >> 37) & UINT64_C(0xff));
    int32_t zero_point = zero_point_bits < 128U
                             ? (int32_t)zero_point_bits
                             : (int32_t)zero_point_bits - 256;
    int64_t product = (int64_t)accumulator * multiplier;
    int64_t rounded;

    if (shift == 0) {
        rounded = product;
    } else {
        uint64_t magnitude = product < 0
                                 ? (uint64_t)(-(product + 1)) + 1U
                                 : (uint64_t)product;
        uint64_t rounded_magnitude =
            (magnitude + (UINT64_C(1) << (shift - 1U))) >> shift;
        rounded = product < 0 ? -(int64_t)rounded_magnitude
                              : (int64_t)rounded_magnitude;
    }

    rounded += zero_point;
    if (rounded > 127) {
        return INT8_MAX;
    }
    if (rounded < -128) {
        return INT8_MIN;
    }
    return (int8_t)rounded;
}

static uint64_t pack_xrequant8_parameters(int32_t multiplier,
                                          uint8_t shift,
                                          int8_t zero_point)
{
    return (uint64_t)(uint32_t)multiplier |
           ((uint64_t)shift << 32) |
           ((uint64_t)(uint8_t)zero_point << 37);
}

static int64_t xrequant8_execute(int32_t accumulator,
                                 uint64_t packed_parameters)
{
    int64_t result;
    int64_t sign_extended_accumulator = accumulator;
    __asm__ volatile (
        ".insn r 0x0b, 0, 1, %0, %1, %2"
        : "=r"(result)
        : "r"(sign_extended_accumulator), "r"(packed_parameters));
    return result;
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

static int check_requant_case(const char *name, int32_t accumulator,
                              int32_t multiplier, uint8_t shift,
                              int8_t zero_point)
{
    uint64_t packed_parameters =
        pack_xrequant8_parameters(multiplier, shift, zero_point);
    int64_t expected = xrequant8_reference(accumulator, packed_parameters);
    int64_t actual = xrequant8_execute(accumulator, packed_parameters);

    if (actual != expected) {
        printf("FAIL %s: expected %lld, got %lld\n\r",
               name, (long long)expected, (long long)actual);
        return 1;
    }
    return 0;
}

static int check_requant_forwarding(void)
{
    const uint64_t packed_parameters =
        pack_xrequant8_parameters(3, 1, -1);
    register uint64_t accumulator;
    int64_t expected =
        xrequant8_reference(11, packed_parameters);

    __asm__ volatile (
        "addi %0, zero, 11\n\t"
        ".insn r 0x0b, 0, 1, %0, %0, %1"
        : "=&r"(accumulator)
        : "r"(packed_parameters));
    if ((int64_t)accumulator != expected) {
        printf("FAIL ALU-to-Xrequant forwarding\n\r");
        return 1;
    }

    static volatile int32_t loaded_accumulator = -1234567;
    expected = xrequant8_reference(loaded_accumulator, packed_parameters);
    __asm__ volatile (
        "lw %0, 0(%2)\n\t"
        ".insn r 0x0b, 0, 1, %0, %0, %1"
        : "=&r"(accumulator)
        : "r"(packed_parameters), "r"(&loaded_accumulator)
        : "memory");
    if ((int64_t)accumulator != expected) {
        printf("FAIL load-to-Xrequant forwarding\n\r");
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
    failures += check_requant_forwarding();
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

    failures += check_requant_case("Xrequant8 positive half", 1, 1, 1, 0);
    failures += check_requant_case("Xrequant8 negative half", -1, 1, 1, 0);
    failures += check_requant_case("Xrequant8 shift zero", -3, 2, 0, 0);
    failures += check_requant_case("Xrequant8 zero point", 3, 1, 1, -1);
    failures += check_requant_case("Xrequant8 upper saturation", 100, 2, 0, 0);
    failures += check_requant_case("Xrequant8 lower saturation", -100, 2, 0, 0);
    failures += check_requant_case("Xrequant8 upper zp saturation",
                                   120, 1, 0, 10);
    failures += check_requant_case("Xrequant8 lower zp saturation",
                                   -120, 1, 0, -10);
    failures += check_requant_case("Xrequant8 positive boundary",
                                   INT32_MAX, 1, 31, 0);
    failures += check_requant_case("Xrequant8 negative boundary",
                                   INT32_MIN, 1, 31, 0);
    for (unsigned i = 0; i < 512; i++) {
        int32_t accumulator = signed_word((uint32_t)next_random(&random_state));
        int32_t multiplier = signed_word((uint32_t)next_random(&random_state));
        uint8_t shift = (uint8_t)(next_random(&random_state) % 32U);
        uint8_t zero_point_bits = (uint8_t)next_random(&random_state);
        int8_t zero_point = (int8_t)(zero_point_bits < 128U
                                         ? (int32_t)zero_point_bits
                                         : (int32_t)zero_point_bits - 256);
        failures += check_requant_case("Xrequant8 randomized",
                                       accumulator, multiplier,
                                       shift, zero_point);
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
    printf("Xqmac8 and Xrequant8 passed: Xqmac8 4 directed, 512 random, "
           "16 chained; Xrequant8 10 directed, 512 random\n\r");
    return 0;
}
