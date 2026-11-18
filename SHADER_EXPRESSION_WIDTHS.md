# Geiss compatibility: mixed expression widths (audit v9)

The original collection v8 audit translated 485/485 authored stages but
compiled 519/723 GLSL variants. Mixed vector arithmetic and intrinsic
argument conversions accounted for many of the errors. Translation alone
is not a compiler or rendering test.

The bounded expression pass works on token-validated, translated GLSL. It
tracks known scalar/vector widths and scalar kinds through local variables,
frame inputs, constructors, constant arrays, earlier helper return types,
and selected intrinsic calls. It inserts casts at arithmetic operators,
not only at the final assignment. Mixed vector lengths narrow to the smaller
vector; scalar operands remain scalars where GLSL accepts them. Integer
operands are promoted when paired with floating operands. Unknown expressions are left to the existing path; this does not implement
a full HLSL type checker. The v10 update tracks transposed matrix dimensions
through supported mul() calls, allowing nested vector arithmetic to narrow
correctly. Vector comparisons produce component-wise Boolean results,
Boolean arithmetic uses explicit numeric conversions, and scalar numeric
conditions are explicitly converted to bool. Numeric vector ternaries use
GLSL mix with a Boolean selector. General vector logical operations and
exact legacy eager evaluation of scalar logical/conditional expressions,
all array forms, and arbitrary helper overload resolution remain outside
this subset.

The generated GLSL also supplies compatible min/max, mixed-width lerp/pow/fmod,
RGB luminance and wide/scalar texture-coordinate overloads. The luminance of
an RGBA sample ignores alpha. Texture coordinates drop trailing components
without changing sampling or blur decoding. No renderer, feedback, HDR,
or preset asset changes are involved.

Run CTest, then the numerical `comp_mixed_expression_widths.milk` fixture
in SDR. The test is green when every check passes. Re-run the original
collection CPU and SPIR-V audits, retaining the generated GLSL and compiler
diagnostics. Do not equate either audit with visual fidelity.

The v9 collection audit compiled 694/723 variants, leaving 22 stages in
21 presets. The `comp_comparison_masks.milk` numerical fixture covers vector
comparison masks, Boolean multiplication, numeric conditions, matrix-vector
result widths, and two-component luminance (dot with the first two weights).
Run all CTest tests and the new fixture before rerunning the collection audit.
