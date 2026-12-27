// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// Parser state a speculative parse saves and restores.
#pragma once

#define FTL_SAVED_STATE(X)                                                                                             \
    X(usize, pos, pos_) X(Func*, fn, fn_) X(Type*, cur_class, cur_class_) X(Var*, this_var, this_var_)                 \
    X(Var*, ret_slot, ret_slot_) X(usize, split_pos, split_pos_) X(Type*, body_class, body_class_) X(u32, floor, floor_) \
    X(u32, ns, cur_ns_) X(int, class_body_depth, class_body_depth_) X(u32, class_inst_depth, class_inst_depth_)        \
    X(u32, nest_depth, nest_depth_) X(bool, no_gt, no_gt_) X(bool, decl_types_lazy, decl_types_lazy_)                  \
    X(bool, in_type_arg, in_type_arg_) X(bool, ref_return_ctx, ref_return_ctx_) X(u32, decltype_depth, decltype_depth_) \
    X(Func*, no_odr_use_fn, no_odr_use_fn_) X(Func*, no_capture_fn, no_capture_fn_) X(usize, rename_pos, rename_pos_)  \
    X(Token, rename_tok, rename_tok_) X(const ContractScope*, contract, contract_) X(PostExit*, post_exit, post_exit_) \
    X(usize, last_contracts, last_contracts_)
