# clang-tidy: readability-identifier-naming crashes on a file that imports modules

The crash the `tidy` target reports as `clang-tidy crashed on <file>: not checked`
([Development](../../../docs/development.md#clang-tidy-and-clice)), reduced to six modules and a two-line file.

**Posted** as a [comment](https://github.com/llvm/llvm-project/issues/221463#issuecomment-8264473015) on [#221463](https://github.com/llvm/llvm-project/issues/221463), an open issue about
the same kind of crash; the text is in [REPORT.md](REPORT.md).

```powershell
pwsh -File tools/repro/clang-tidy-identifier-naming/run.ps1 [-Out <folder>] [-Tries <count>]
```

It needs `clang++` and `clang-tidy` on `PATH` and Visual Studio's `std` module.

## It depends on the folder

With the same sources and flags, clang-tidy crashes or not depending on how long the paths are: the output folder's and
this folder's. In one sweep of 24 folder names it crashed for 10. For one pair of folders the result is always the same.

So the script tries the output folder first, then folders in it with longer and longer names, until clang-tidy crashes
(it prints the stack dump and exits 0) or `-Tries` folders were tried (25 by default, about 8 seconds each; it exits 1).
Finding no crash proves nothing: from one start none of the next 22 lengths crashed. Then give a shorter `-Out`, or run a
copy of this folder from another place.

With clang-tidy 22.1.7 on Windows and the default output folder:

```
output folder of 62 characters: clang-tidy exit -1073741819
...
1.	<eof> parser at end of file
2.	ASTMatcher: Processing 'readability-identifier-naming' against:
	TranslationUnitDecl : <<invalid sloc>>
No bound nodes
Exception Code: 0xC0000005
```

## What is known

- **The cause, traced on Linux** with the files of #221463 and clang-tidy 22.1.7: while
  `RecursiveASTVisitor::TraverseTemplateInstantiations` loops over a template's list of specializations, the loop's body
  loads more of them from a BMI. The list grows into a new buffer, and the loop goes on in the old one. The trace was made
  with another check; `readability-identifier-naming` crashes on the same files, with the same bad pointer.
- **That the crash on Windows is the same bug is an assumption**: LLVM's Windows binaries have no symbols.
- [#176629](https://github.com/llvm/llvm-project/issues/176629) (open) is of the same family. Its own example is fixed
  since 22.1.0 ([PR #150430](https://github.com/llvm/llvm-project/pull/150430)), which doesn't cover a list that grows
  during the loop.
- Not tested: clang-tidy 23 and trunk. The loop's source is unchanged on LLVM's main (2026-12-31).
- `log_mod.cppm` is what is left of spdlog and {fmt} (MIT) in a global module fragment, reduced automatically.

LLVM's [AI Tool Use Policy](https://llvm.org/docs/AIToolPolicy.html) asks that text written with an AI is labelled and kept
apart from a person's own. So REPORT.md needs both: the line that says it was written with an AI assistant stays, and the
reporter replaces the line in brackets with words of their own.
