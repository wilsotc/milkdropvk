# Audit-driven shader declarations

The original-preset audit reported 115 rejected stages with unsupported declarations before `shader_body` (49 warp and 66 composite). This update targets numeric scratch declarations, not a claim that all 115 shaders now translate.

- Scalar aliases `float1` and `half1` map to GLSL `float` in declarations, constructors, helper signatures and assignments.
- Numeric prelude declarations can contain multiple declarators, with or without initializers. `static` is accepted at global scope; `const` is enforced by the translator. Scratch globals are private to each shader invocation, shared with helper functions, and initialized in declaration order after the generated MilkDrop inputs. Uninitialized globals are zeroed (a deterministic port convention, not persistent state). Global names cannot be redeclared in a helper or the body.
- Local comma-separated declarations are emitted in order as separate statements. Commas within function/constructor calls and index expressions are preserved. Multi-declarator loop headers are still rejected.
- The compatibility macros `M_PI`, `M_PI_2` (two pi, not pi/2) and `M_INV_PI_2` (1/(two pi)) are available through the preprocessor.
- Texture and blur dependencies include global initializers. Initializers can refer to earlier globals and frame inputs but not user helper functions. `ret` is only available inside the shader body.
- Unsupported prelude declarations now include their first 80 characters in the diagnostic. Arrays, structs, arbitrary uniforms, function overloading and general HLSL expression typing are still outside this subset.

`comp_global_declarations.milk` uses both shader stages to verify global declarations, initialization order, helper mutation, local multi-declarations and the legacy constants. It should render green. `pixel_shader_translation` loads this fixture and compiles the generated stages if glslc is available; `fixture_semantics` asserts both authored stages translate.

References: https://www.geisswerks.com/milkdrop/milkdrop_preset_authoring.html ; legacy shader header constants reproduced in https://hydrogenaudio.org/index.php/topic,125418.msg1061458.html.
