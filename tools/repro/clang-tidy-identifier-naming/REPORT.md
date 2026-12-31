Status: comment on #221463 (https://github.com/llvm/llvm-project/issues/221463, open)
Suggested labels: none needed; the issue already has `clang-tidy`, `clang:modules`, `crash`

Before posting (not part of the body): LLVM's AI Tool Use Policy (https://llvm.org/docs/AIToolPolicy.html) requires AI-written comments to be labelled and kept apart from human-written text. Replace the bracketed line at the top of the body with a sentence or two of your own, and keep the label under it.

Title: (none, it is a comment)

---

[Write one or two sentences in your own words here, for example that you see this crash in your own modules code with `readability-identifier-naming`.]

*The rest of this comment was written with an AI assistant (Claude), which also ran the commands and the debugger.*

The specialization list grows while `TraverseTemplateInstantiations` iterates over it, and the iterator is left pointing into the freed buffer. I traced this with the `device.cppm` from this issue and the `LLVM-22.1.7-Linux-X64` release archive.

**Trace**

The modules were built with `-fmodule-output`, as in `build.sh`. Flags were reduced to `-std=c++26 -stdlib=libc++ -w` (it still crashes), with the check `bugprone-bool-pointer-implicit-conversion`. In gdb, for the `ClassTemplateDecl` whose loop crashes:

| moment | buffer of the specialization vector | size |
|---|---|---|
| loop starts (`begin` and `end` taken) | `0x55555de1dec0` | 70 |
| crash, second iteration (iterator is `0x55555de1dec8`) | `0x55555e186220` | 72 |

So the two loads in `spec_begin()` and `spec_end()` agree here. The list grows later, in the body of the first iteration. A watchpoint on the buffer pointer stops here:

```
#0  llvm::SmallVectorBase<unsigned int>::grow_pod
#1  llvm::FoldingSetVector<clang::ClassTemplateSpecializationDecl, ...>::GetOrInsertNode
#2  clang::ASTDeclReader::VisitClassTemplateSpecializationDeclImpl
#3  clang::declvisitor::Base<...>::Visit
#4  clang::ASTDeclReader::Visit
#5  clang::Sema::runWithSufficientStackSpace
#6  clang::ASTReader::ReadDeclRecord
#7  clang::ASTReader::GetDecl
#8  clang::serialization::AbstractTypeReader<clang::ASTRecordReader>::readRecordType
#9  clang::ASTReader::readTypeRecord
#10 clang::ASTReader::GetType
#11 clang::serialization::AbstractTypeReader<clang::ASTRecordReader>::readTemplateSpecializationType
```

The loop then reads the next element from the old buffer, gets `0xffffffffffffffff`, and dereferences it.

This would explain why the crash comes and goes with unrelated edits: it depends on whether the list outgrows its capacity during the loop, and on what reuses the freed memory.

#150430 (in 22.1.0) made the loads complete before the loop starts. It does not cover growth during the loop. This is the remaining hazard described in the last comment of #176629. The loop, `for (auto *SD : D->specializations())` in `RecursiveASTVisitor.h`, is the same on `main` at 8ac672c2454d. I have not run 23 or `main`.

**It also crashes `readability-identifier-naming`**

That check walks the whole TU with its own `RecursiveASTVisitor`. With the same `device.cppm` and `importer.cpp`, `--checks=-*,readability-identifier-naming --config={}` crashed on every run (3 of 3):

```
Stack dump:
1.	<eof> parser at end of file
2.	ASTMatcher: Processing 'readability-identifier-naming' against:
	TranslationUnitDecl : <<invalid sloc>>
No bound nodes
 #3 clang::RecursiveASTVisitor<clang::tidy::(anonymous namespace)::RenamerClangTidyVisitor>::TraverseDecl(clang::Decl*)
 #4 clang::RecursiveASTVisitor<clang::tidy::(anonymous namespace)::RenamerClangTidyVisitor>::TraverseDecl(clang::Decl*)
 #5 clang::RecursiveASTVisitor<clang::tidy::(anonymous namespace)::RenamerClangTidyVisitor>::TraverseDecl(clang::Decl*)
 #6 clang::RecursiveASTVisitor<clang::tidy::(anonymous namespace)::RenamerClangTidyVisitor>::TraverseDecl(clang::Decl*)
 #7 clang::tidy::RenamerClangTidyCheck::check(clang::ast_matchers::MatchFinder::MatchResult const&)
```

The faulting load is the same: a list element of `0xffffffffffffffff`. I did not trace the buffer for this check.

**Windows**

clang-tidy 22.1.7 on `x86_64-pc-windows-msvc` with the MSVC STL ends with the same "Stack dump" lines for `readability-identifier-naming`, followed by `Exception Code: 0xC0000005`, on a TU that only imports one module. Those modules also mix standard headers in the global module fragment with `import std`. With identical sources, the crash there depends on the length of the folder's path. The Windows release binary has no symbols, so I can only assume it is the same bug.
