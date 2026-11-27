Taken from: https://github.com/crosire/reshade (ReShade by Patrick Mours)
Tag: v6.8.0 (commit 18deaa52de0c425a78b329e9cb3c497281cd00ec, 2026-08-02)
Fetched: 2026-11-26 with curl.exe from https://raw.githubusercontent.com/crosire/reshade/v6.8.0/<path>, each file checked against
the SHA-256 in docs/superpowers/plans/2026-11-26-yavcu-plan-24-reshade-filter.md (Task 1).
Files (path in the repository -> name here, SHA-256):
  source/effect_codegen.hpp -> effect_codegen.hpp  sha256 5eab66de38d61b8cf8ef036085e2914a0d20c81691bd9691229d95532e3bc532
  source/effect_codegen_hlsl.cpp -> effect_codegen_hlsl.cpp  sha256 294b2f9961dec5034065979bd7100eb77465b2f8c54140bc82b957719a498c73
  source/effect_expression.cpp -> effect_expression.cpp  sha256 e41ac27190d9eb30e2227f5ae2d205e6b32708e08d0044e44937e4c757435662
  source/effect_expression.hpp -> effect_expression.hpp  sha256 7f652ce4af688ef7c1a16bfda251a855ad8c0b9dbea5e85047a28bedf50d2c34
  source/effect_lexer.cpp -> effect_lexer.cpp  sha256 03612358eb582d77b185bb3c5379e9cb54deaf076a6d0ec6d797d2b018b9427b
  source/effect_lexer.hpp -> effect_lexer.hpp  sha256 80d464c306678c8029c4185a593f2d7d6261f135dbb5f892554b29625e896f10
  source/effect_module.hpp -> effect_module.hpp  sha256 383e91286d8351ebb62ed7b500aced349fbbfba205cb65917473842ced6a01c7
  source/effect_parser.hpp -> effect_parser.hpp  sha256 c708941973667946c89de3e0f4f257badfc1e79f297edc5494de88b2729cabcd
  source/effect_parser_exp.cpp -> effect_parser_exp.cpp  sha256 8bea9ec2b0abb1982fe561cadae3b8c04e5d46fe8712684144301fc74206709c
  source/effect_parser_stmt.cpp -> effect_parser_stmt.cpp  sha256 5ebfa9ed1784ad6bd3f8eaeac88e0d6308d0777ba3ad3841e720a8f7fb86cfb3
  source/effect_preprocessor.cpp -> effect_preprocessor.cpp  sha256 9137b441bd7b111fa6067f0a2eef510193d2f45441e2588965ea09596565a863
  source/effect_preprocessor.hpp -> effect_preprocessor.hpp  sha256 265a25de71e6ed96db4fd1c8fc2831c588969dc5a57a8305a869b5dc85465357
  source/effect_symbol_table.cpp -> effect_symbol_table.cpp  sha256 d94dfbef056dad76043288f2e8894efc9b9c3bce3010720ccf6dada558442a49
  source/effect_symbol_table.hpp -> effect_symbol_table.hpp  sha256 ab1e4eaed12469b2aa3669375044f82c16efc5257b1e27d03b3796eb915e94ce
  source/effect_symbol_table_intrinsics.inl -> effect_symbol_table_intrinsics.inl  sha256 5e49a5e74f0b9ee68ccb1d0dc92ba8d330bb378946e46cb3c22a7d83755846b3
  source/effect_token.hpp -> effect_token.hpp  sha256 2635a1f013eda6a49cb5e87a28a3dad1f0ee1870ef6645a59c4c69ecbb028666
  LICENSE.md -> LICENSE.md  sha256 237ded5b8344f820113efab1e65e91e1f159d9202c5b4856606a0590d3ffdab0
Licence: BSD-3-Clause (LICENSE.md; each source file names it in its SPDX line). Compatible with YAVCU's GPL-2.0-or-later.
Changes: none. ReShade's effect compiler: the preprocessor, lexer, parser, symbol table, expressions and the HLSL code generator.
The program builds them as the static library reshadefx (src/CMakeLists.txt) and runs them in src/reshade/effect_compiler.cpp; it
compiles the HLSL itself with D3DCompile (src/reshade/effect_runtime.cpp). Not taken: the DXBC, DXIL, GLSL and SPIR-V generators.
