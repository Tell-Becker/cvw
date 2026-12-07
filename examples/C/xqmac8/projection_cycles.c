#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TOKENS 16
#define INPUT_FEATURES 192
#define OUTPUT_FEATURES 192

static int8_t activations[TOKENS * INPUT_FEATURES] __attribute__((aligned(8)));
static int8_t transposed_weights[OUTPUT_FEATURES * INPUT_FEATURES]
    __attribute__((aligned(8)));
static int32_t scalar_output[TOKENS * OUTPUT_FEATURES];
static int32_t xqmac8_output[TOKENS * OUTPUT_FEATURES];

static uint32_t random_state = UINT32_C(0x6d2b79f5);

static uint32_t next_random(void)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

static int8_t random_i8(void)
{
    uint32_t byte = next_random() & 0xffU;
    int32_t value = byte < 128U ? (int32_t)byte : (int32_t)byte - 256;
    return (int8_t)value;
}

static uint64_t read_cycle(void)
{
    uint64_t cycle;
    __asm__ volatile ("rdcycle %0" : "=r"(cycle) :: "memory");
    return cycle;
}

static uint64_t load_packed_i8x8(const int8_t *values)
{
    uint64_t packed;
    memcpy(&packed, values, sizeof(packed));
    return packed;
}

static uint64_t xqmac8_execute(uint64_t accumulator,
                              uint64_t packed_left,
                              uint64_t packed_right)
{
    __asm__ volatile (
        ".insn r 0x0b, 0, 0, %0, %1, %2"
        : "+r"(accumulator)
        : "r"(packed_left), "r"(packed_right));
    return accumulator;
}

static void prepare_data(void)
{
    for (int index = 0; index < TOKENS * INPUT_FEATURES; index++) {
        activations[index] = random_i8();
    }
    for (int index = 0; index < OUTPUT_FEATURES * INPUT_FEATURES; index++) {
        transposed_weights[index] = random_i8();
    }
}

__attribute__((noinline))
static void matrix_multiply_scalar(void)
{
    for (int token = 0; token < TOKENS; token++) {
        for (int output_feature = 0; output_feature < OUTPUT_FEATURES;
             output_feature++) {
            int32_t accumulator = 0;
            for (int input = 0; input < INPUT_FEATURES; input++) {
                accumulator +=
                    (int32_t)activations[token * INPUT_FEATURES + input] *
                    (int32_t)transposed_weights[
                        output_feature * INPUT_FEATURES + input];
            }
            scalar_output[token * OUTPUT_FEATURES + output_feature] =
                accumulator;
        }
    }
}

__attribute__((noinline))
static void matrix_multiply_xqmac8(void)
{
    for (int token = 0; token < TOKENS; token++) {
        for (int output_feature = 0; output_feature < OUTPUT_FEATURES;
             output_feature++) {
            uint64_t accumulator = 0;
            for (int input = 0; input < INPUT_FEATURES; input += 8) {
                uint64_t packed_activations = load_packed_i8x8(
                    &activations[token * INPUT_FEATURES + input]);
                uint64_t packed_weights = load_packed_i8x8(
                    &transposed_weights[output_feature * INPUT_FEATURES +
                                        input]);
                accumulator = xqmac8_execute(accumulator,
                                             packed_activations,
                                             packed_weights);
            }
            xqmac8_output[token * OUTPUT_FEATURES + output_feature] =
                (int32_t)accumulator;
        }
    }
}

int main(void)
{
    prepare_data();

    uint64_t scalar_start = read_cycle();
    matrix_multiply_scalar();
    uint64_t scalar_cycles = read_cycle() - scalar_start;

    uint64_t xqmac8_start = read_cycle();
    matrix_multiply_xqmac8();
    uint64_t xqmac8_cycles = read_cycle() - xqmac8_start;

    unsigned mismatches = 0;
    int64_t checksum = 0;
    for (int token = 0; token < TOKENS; token++) {
        for (int output_feature = 0; output_feature < OUTPUT_FEATURES;
             output_feature++) {
            int64_t reference = 0;
            for (int input = 0; input < INPUT_FEATURES; input++) {
                reference +=
                    (int64_t)activations[token * INPUT_FEATURES + input] *
                    (int64_t)transposed_weights[
                        output_feature * INPUT_FEATURES + input];
            }

            int index = token * OUTPUT_FEATURES + output_feature;
            int32_t expected = (int32_t)reference;
            if (scalar_output[index] != expected ||
                xqmac8_output[index] != expected) {
                mismatches++;
            }
            checksum += xqmac8_output[index];
        }
    }
    if (mismatches != 0) {
        printf("Projection slice failed: %u mismatches\n\r", mismatches);
        return 1;
    }

    printf("Projection slice passed: %d x %d by %d x %d; "
           "%d MACs; checksum %lld\n\r",
           TOKENS, INPUT_FEATURES, INPUT_FEATURES, OUTPUT_FEATURES,
           TOKENS * INPUT_FEATURES * OUTPUT_FEATURES,
           (long long)checksum);
    printf("Cycle counts: scalar=%llu Xqmac8=%llu\n\r",
           (unsigned long long)scalar_cycles,
           (unsigned long long)xqmac8_cycles);
    return 0;
}
