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
operands are promoted when paired with floating operands. Unknown and matrix
expressions are left to the existing path; this does not implement a full
HLSL type checker. Comparisons, ternaries, all array forms, and overload
resolution of arbitrary user functions remain separate work.

The generated GLSL also supplies compatible min/max, mixed-width lerp/pow/fmod,
RGB luminance and wide/scalar texture-coordinate overloads. The luminance of
an RGBA sample ignores alpha. Texture coordinates drop trailing components
without changing sampling or blur decoding. No renderer, feedback, HDR,
or preset asset changes are involved.

Run CTest, then the numerical `comp_mixed_expression_widths.milk` fixture
in SDR. The test is green when every check passes. Re-run the original
collection CPU and SPIR-V audits, retaining the generated GLSL and compiler
diagnostics. Do not equate either audit with visual fidelity.
