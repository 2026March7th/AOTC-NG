/* Included in ScarletNX codegen.c, after recursive static discovery.
   ELF jump tables can live outside PT_LOAD|X. Computed branches may
   enter a block with no symbol, relocation, FDE or direct predecessor.
   Complete the uncovered runs once, before backend code generation.
   Never follow the guest's computed address during execution. */
/* A PC thunk can return its link address in x0. An ADD/SUB immediate
   followed by BR then has a static candidate even without a relocation.
   This contributes a discovery hint only. The actual BR is unchanged. */
static void link_relative_target(SnxCodegen* cg, SnxU64 pc, SnxU32 branch, AddressSet* extra) {
    SnxU32 add, prev;
    if (!snx_codegen_word(cg, pc - 4, &add) || (add & 0xbf800000u) != 0x91000000u ||
        (add & 31) != ((branch >> 5) & 31) || !snx_codegen_word(cg, pc - 8, &prev)) return;
    SnxU64 link = pc - 4;
    unsigned src = (add >> 5) & 31;
    if ((prev & 0xffffffe0u) == 0xaa0003e0u && (prev & 31) == src) { /* mov xN, x0 */
        link -= 4;
        src = 0;
        if (!snx_codegen_word(cg, link - 4, &prev)) return;
    }
    if (src || (prev & 0xfc000000u) != 0x94000000u) return;
    SnxU64 delta = (SnxU64)((add >> 10) & 4095) << ((add & (1u << 22)) ? 12 : 0);
    SnxU64 target = (add & (1u << 30)) ? link - delta : link + delta;
    if (!(target & 3) && snx_codegen_module(cg, target)) set_add(extra, target);
}

/* Some optimized switches mask an index in another block or callee.
   When there is no proven bound, keep a bounded set of additional case
   labels. This cannot change the value loaded or select a branch. */
static void indirect_entries(SnxCodegen* cg, SnxU64 pc, SnxU32 word, AddressSet* extra) {
    if (!is_br(word)) return;
    link_relative_target(cg, pc, word, extra);
    JumpTable table;
    if (!jump_table_shape(cg, pc, word, &table)) return;
    /* Clang uses word-scaled small indices or signed byte displacements
       from LDRSW. The latter can jump backwards from the case base. */
    if (!((table.width <= 2 && table.scale == 2) ||
          (table.width == 4 && table.sign && table.scale == 0))) return;
    /* A scheduler can copy the index before its comparison, then compare
       the original register. Look for a bound on each source register.
       Use this solely for labels, never for eliminating the range check. */
    unsigned reg = table.index_reg;
    unsigned count = table_bound(cg, table.load, reg);
    for (unsigned i = 1; !count && i <= 16; ++i) {
        SnxU32 prev;
        if (!snx_codegen_word(cg, table.load - 4 * i, &prev)) break;
        if (!writes_reg(prev, reg)) continue;
        if ((prev & 0x7fe0ffe0u) != 0x2a0003e0u) break;
        reg = (prev >> 16) & 31;
        count = table_bound(cg, table.load, reg);
    }
    if (!count) count = 64;
    if (count > SNX_JUMP_TABLE_MAX) count = SNX_JUMP_TABLE_MAX;
    for (unsigned i = 0; i < count; ++i) {
        SnxU64 target;
        if (!entry_target(cg, &table, i, &target)) break;
        if (!(target & 3) && snx_codegen_module(cg, target)) set_add(extra, target);
    }
}

/* Inline words after BR/RET can precede a computed landing site with no
   relocation. Give the first few words of an otherwise unreferenced block
   entry labels. Do not split functions already reached by normal discovery
   or change the branch itself. A zero word ends the synthetic extent. */
static int ends_indirect(SnxU32 word) {
    return is_br(word) || (word & 0xfffffc1fu) == 0xd65f0000u;
}

static void android_static_blocks(SnxCodegen* cg, const size_t* explored, AddressSet* extra) {
    for (size_t i = 0; i < cg->module_count; ++i) {
        const SnxCodeImage* m = &cg->modules[i];
        SnxU64 pc = m->base + m->text_off;
        const SnxU64 end = pc + (m->text_size & ~(SnxU64)3);
        unsigned after = 0;
        while (pc < end) {
            SnxU32 word;
            word = snx_code_image_word(m, (size_t)(pc - m->base));
            indirect_entries(cg, pc, word, extra);
            if (explored_has(cg, explored, pc) || !word) {
                after = ends_indirect(word) ? 6 : 0;
                pc += 4;
                continue;
            }
            /* Bound the size of the synthetic extent. Zero words (UDF #0)
               are common alignment padding. Don't span another function. */
            SnxU64 first = pc;
            do {
                if (pc != first) indirect_entries(cg, pc, word, extra);
                if (after) {
                    /* leaders() already covers the immediate successor. */
                    if (after < 6) set_add(extra, pc);
                    --after;
                }
                if (ends_indirect(word)) after = 6;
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
