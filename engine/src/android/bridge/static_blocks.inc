/* Included in ScarletNX codegen.c, after recursive static discovery.
   ELF jump tables can live outside PT_LOAD|X. Computed branches may
   enter a block with no symbol, relocation, FDE or direct predecessor.
   Complete the uncovered runs once, before backend code generation.
   Never follow the guest's computed address during execution. */
static void android_static_blocks(SnxCodegen* cg, const size_t* explored, AddressSet* extra) {
    for (size_t i = 0; i < cg->module_count; ++i) {
        const SnxCodeImage* m = &cg->modules[i];
        SnxU64 pc = m->base + m->text_off;
        const SnxU64 end = pc + (m->text_size & ~(SnxU64)3);
        while (pc < end) {
            SnxU32 word;
            if (explored_has(cg, explored, pc) || !snx_codegen_word(cg, pc, &word) || !word) {
                pc += 4;
                continue;
            }
            /* Bound the size of the synthetic extent. Zero words (UDF #0)
               are common alignment padding. Don't span another function. */
            SnxU64 first = pc;
            do {
                SnxA64Insn insn;
                SnxA64Flow flow = decode(cg, word, &insn);
                SnxU64 target = 0;
                if (flow == SNX_A64_FLOW_B || flow == SNX_A64_FLOW_BC || flow == SNX_A64_FLOW_BL)
                    target = snx_a64_branch_target(&insn, pc);
                else if (flow == SNX_A64_FLOW_PLAIN)
                    target = taken_address(cg, pc, word);
                if (target && !(target & 3) && snx_codegen_module(cg, target)) set_add(extra, target);
                pc += 4;
            } while (pc < end && pc - first < 1024 && !explored_has(cg, explored, pc) &&
                     snx_codegen_word(cg, pc, &word) && word);
            add_function(cg, first, pc, NULL);
            if (pc < end && explored_has(cg, explored, pc)) set_add(extra, pc);
        }
    }
}
