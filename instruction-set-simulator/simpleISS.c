#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

static int cycles = 0;
static int exec_ins = 0;
static int mem_hits = 0;
static int total_ldst = 0;
static int cmp_eq = 0;

static int registers[6] = {0, 0, 0, 0, 0, 0};
static int memory[256] = {0};
static bool cache[256] = {false};

typedef struct {
    int pcount;
    char ins[128];
} instruction;

instruction* load_instructions(FILE *file, int *count) {
    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    rewind(file);
    char *buffer = malloc(file_size + 1);
    if (!buffer) {
        exit(EXIT_FAILURE);
    }

    size_t bytes_read = fread(buffer, 1, file_size, file);
    buffer[bytes_read] = '\0';

    int line_count = 0;
    for (int i = 0; i < bytes_read; i++) {
        if (buffer[i] == '\n') line_count++;
    }

    instruction *instructions = malloc(line_count * sizeof(instruction));
    if (!instructions) {
        free(buffer);
        exit(EXIT_FAILURE);
    }

    char *line = buffer;
    int index = 0;
    for (int i = 0; i < line_count; i++) {
        char *next_line = strchr(line, '\n');
        if (next_line) *next_line = '\0';
        sscanf(line, "%d %[^\n]", &instructions[index].pcount, instructions[index].ins);
        index++;
        if (next_line) line = next_line + 1;
    }

    free(buffer);
    *count = line_count;
    return instructions;
}

instruction* find_instruction(instruction* instructions, int count, int target_pcount) {
    for (int i = 0; i < count; i++) {
        if (instructions[i].pcount == target_pcount)
            return &instructions[i];
    }
    return NULL;
}

typedef enum {
    INS_MOV,
    INS_ADD,
    INS_CMP,
    INS_JE,
    INS_JMP,
    INS_LD,
    INS_ST,
    INS_UNKNOWN
} instruction_type;

instruction_type get_instruction_type(const char *opcode) {
    switch(opcode[0]) {
        case 'M':
            return (opcode[1] == 'O' && opcode[2] == 'V' && opcode[3] == '\0') ? INS_MOV : INS_UNKNOWN;
        case 'A':
            return (opcode[1] == 'D' && opcode[2] == 'D' && opcode[3] == '\0') ? INS_ADD : INS_UNKNOWN;
        case 'C':
            return (opcode[1] == 'M' && opcode[2] == 'P' && opcode[3] == '\0') ? INS_CMP : INS_UNKNOWN;
        case 'J':
            if (opcode[1] == 'E' && opcode[2] == '\0') return INS_JE;
            if (opcode[1] == 'M' && opcode[2] == 'P' && opcode[3] == '\0') return INS_JMP;
            return INS_UNKNOWN;
        case 'L':
            return (opcode[1] == 'D' && opcode[2] == '\0') ? INS_LD : INS_UNKNOWN;
        case 'S':
            return (opcode[1] == 'T' && opcode[2] == '\0') ? INS_ST : INS_UNKNOWN;
        default:
            return INS_UNKNOWN;
    }
}

void simulate(instruction *instructions, int count) {
    int current_index = 0;
    char opcode[10];

    while (current_index < count) {
        exec_ins++;

        if (sscanf(instructions[current_index].ins, "%s", opcode) != 1) {
            current_index++;
            continue;
        }

        instruction_type ins_type = get_instruction_type(opcode);
        
        switch (ins_type) {
            case INS_MOV: {
                int reg, value;
                if (sscanf(instructions[current_index].ins, "MOV R%d, %d", &reg, &value) == 2) {
                    if (reg < 1 || reg > 6) {
                        fprintf(stderr, "Invalid register in MOV: %s\n", instructions[current_index].ins);
                    } else {
                        registers[reg - 1] = value;
                    }
                }
                cycles += 1;
                current_index++;
                break;
            }
            
            case INS_ADD: {
                int reg, reg2, value;
                if (sscanf(instructions[current_index].ins, "ADD R%d, R%d", &reg, &reg2) == 2) {
                    if (reg < 1 || reg > 6 || reg2 < 1 || reg2 > 6) {
                        fprintf(stderr, "Invalid registers in ADD: %s\n", instructions[current_index].ins);
                    } else {
                        registers[reg - 1] += registers[reg2 - 1];
                    }
                }
                else if (sscanf(instructions[current_index].ins, "ADD R%d, %d", &reg, &value) == 2) {
                    if (reg < 1 || reg > 6) {
                        fprintf(stderr, "Invalid register: %s\n", instructions[current_index].ins);
                    } else {
                        registers[reg - 1] += value;
                    }
                }
                cycles += 1;
                current_index++;
                break;
            }
            
            case INS_CMP: {
                int reg, reg2;
                if (sscanf(instructions[current_index].ins, "CMP R%d, R%d", &reg, &reg2) == 2) {
                    if (reg < 1 || reg > 6 || reg2 < 1 || reg2 > 6) {
                        fprintf(stderr, "Invalid registers in CMP: %s\n", instructions[current_index].ins);
                    } else {
                        cmp_eq = (registers[reg - 1] == registers[reg2 - 1]) ? 1 : 0;
                    }
                }
                cycles += 1;
                current_index++;
                break;
            }
            
            case INS_JE: {
                int target;
                if (sscanf(instructions[current_index].ins, "JE %d", &target) == 1) {
                    cycles += 1;
                    if (cmp_eq) {
                        instruction *target_node = find_instruction(instructions, count, target);
                        if (target_node == NULL) {
                            fprintf(stderr, "Jump target %d not found\n", target);
                            return;
                        }
                        current_index = target_node - instructions;
                    } else {
                        current_index++;
                    }
                } else {
                    current_index++;
                }
                break;
            }
            
            case INS_JMP: {
                int target;
                if (sscanf(instructions[current_index].ins, "JMP %d", &target) == 1) {
                    cycles += 1;
                    instruction *target_node = find_instruction(instructions, count, target);
                    if (target_node == NULL) {
                        fprintf(stderr, "Target %d not found\n", target);
                        return;
                    }
                    current_index = target_node - instructions;
                } else {
                    current_index++;
                }
                break;
            }
            
            case INS_LD: {
                int reg, reg_source;
                if (sscanf(instructions[current_index].ins, "LD R%d, [R%d]", &reg, &reg_source) == 2) {
                    total_ldst++;
                    int addr = registers[reg_source - 1];
                    if (addr < 0 || addr > 255) {
                        fprintf(stderr, "Memory address out of range: %d\n", addr);
                        addr = 0;
                    }
                    if (cache[addr]) {
                        cycles += 2;  // hit
                        mem_hits++;
                    } else {
                        cache[addr] = true;
                        cycles += 45;  // miss
                    }
                    if (reg < 1 || reg > 6) {
                        fprintf(stderr, "Invalid register in LD: %s\n", instructions[current_index].ins);
                    } else {
                        registers[reg - 1] = memory[addr];
                    }
                }
                current_index++;
                break;
            }
            
            case INS_ST: {
                int reg_addr, reg_source;
                if (sscanf(instructions[current_index].ins, "ST [R%d], R%d", &reg_addr, &reg_source) == 2) {
                    total_ldst++;
                    int addr = registers[reg_addr - 1];
                    if (addr < 0 || addr > 255) {
                        fprintf(stderr, "Out of range: %d\n", addr);
                        addr = 0;
                    }
                    if (cache[addr]) {
                        cycles += 2;  // hit
                        mem_hits++;
                    } else {
                        cache[addr] = true;
                        cycles += 45;  // miss
                    }
                    memory[addr] = registers[reg_source - 1];
                }
                current_index++;
                break;
            }
            
            case INS_UNKNOWN:
            default:
                fprintf(stderr, "Unknown instruction: %s\n", instructions[current_index].ins);
                current_index++;
                exec_ins--;
                break;
        }
    }
}

int main(int argc, char *argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <assembly_file>\n", argv[0]);
        return EXIT_FAILURE;
    }

    FILE *file = fopen(argv[1], "r");
    if (file == NULL) {
        perror("Error opening file");
        return EXIT_FAILURE;
    }

    int count;
    instruction *instructions = load_instructions(file, &count);
    fclose(file);

    simulate(instructions, count);

    printf("Total number of executed instructions: %d\n", exec_ins);
    printf("Total number of clock cycles: %d\n", cycles);
    printf("Number of hits to local memory: %d\n", mem_hits);
    printf("Total number of executed LD/ST instructions: %d\n", total_ldst);

    free(instructions);
    return EXIT_SUCCESS;
}