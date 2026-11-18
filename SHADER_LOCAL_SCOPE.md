# Audit-driven shader local scope and input copies

The original MilkDrop shader header aliases `q1..q32` to the components of
`_qa.._qh`. MilkDropVK now generates equivalent GLSL aliases over private
(invocation-local) vectors initialized from the existing UBO. Writes to either
spelling affect the other spelling, but never the UBO, EEL state, or the other
shader stage. `rand_preset` and `rand_frame` are writable private copies too.
Other input write restrictions remain unchanged.

The translator now distinguishes declarations in an outer scope from duplicate
declarations in the same scope. Inner declarations may shadow outer globals or
locals; names that collide with known math intrinsics are also renamed to
unique `md_local_N` identifiers. Initializers resolve against the outer scope
before the new binding is installed. Scope exit restores the outer binding,
including its const status. User declarations of q-register aliases themselves
remain rejected. Helper parameters retain the prior restrictions.

`comp_shader_local_scope.milk` tests warp/composite isolation, packed register
aliasing, helper writes, random input copies, and local name shadowing. Green
means the numeric checks passed. No Vulkan layout/HDR changes are needed.
