# C++ Coding Style Guide

Use these conventions for first-party C++ code. See [Architecture](docs/Architecture.md) for component boundaries.

## Naming

| Construct | Convention | Examples |
|---|---|---|
| Classes, structs, aliases, concepts, templates, namespaces | `UpperCamelCase` | `ProjectInfo`, `ProgramAnalysisManager` |
| Enum types | `EUpperCamelCase` | `EApplicationState`, `ELogLevel` |
| Enum values | `UpperCamelCase` | `EApplicationState::ProjectOpen` |
| Functions and methods | `UpperCamelCase` | `LoadProject()`, `ValidateMetadata()` |
| Public struct/data fields | `UpperCamelCase` | `DisplayName`, `CreatedUtc` |
| Private/protected members | `UpperCamelCase_` | `State_`, `ActiveProject_` |
| Parameters and local variables | `lowerCamelCase` | `projectInfo`, `displayName` |
| Named constants | `KUpperCamelCase` | `KMaxBlocks`, `KCurrentFormatVersion` |

Treat initialisms as words inside identifiers:

```text
Id Uuid Utc Ui Vm Ir Pdb Api Json Sqlite
```

Prefer:

```cpp
ProjectId
CreatedUtc
SqliteConnection
VirtualIrBuilder
```

rather than forms such as `ProjectID`, `CreatedUTC`, or `SQLITEConnection`.

Keep external names in their official form when appropriate, such as `Qt`, `FFmpeg`, or library APIs.

## Files and Directories

First-party C++ files and source directories use `UpperCamelCase`.

```text
ProgramAnalysis/
ProgramAnalysisManager.h
ProgramAnalysisManager.cpp
```

Do not rename third-party files or persisted interfaces merely to match source style.

## Function Parameters, Calls and Statements

Keep parameter lists, call arguments, and statement parameter contents (the 'if' part of an if statement) on one line always.

```cpp
Result<ProjectInfo> OpenProject(const std::filesystem::path& projectFile, const bool validateFirst);

auto result = OpenProject(projectFile, true);

if (error.Category != ERefusalCategory::ReadbackMismatch || !source || source->Owners().size() != 1 || !std::ranges::binary_search(selected, source->Owners().front()) || std::ranges::none_of(ctx.Batch.Faults, [&](const FaultMapping& fault)
{
}
```

Never wrap at an argument boundary when long types or expressions make the list hard
to scan. Apply this to declarations, definitions, and calls. A short named local can
clarify a complex argument before the call.

```cpp
auto report = BuildCoverageReport(source, selectedFunctions, settings.Coverage.IncludeRejectedFunctions, settings.Coverage.IncludeSourceRanges);
```

## Switch Statement Cases

Keep bodies of switch statement cases always after a new line, indented from the switch keyword, and in curly braces when the body is multiline:

```cpp
switch (request.Kind)
{
	case ECommand::List:
	{
		const SourceAnalysis analysis(image, ERecoveryScope::Image, {}, options.Speculative);
		
		ListEntries(analysis, stdout, request.Json);
		return 0;
	}
	
	case ECommand::Roots:
	{
		ListRoots(image, options.Speculative);
		return 0;
	}
		
	case ECommand::Roots: 
	{
		ListRoots(image, options.Speculative);
		return 0;
	}
		
	case ECommand::Inspect:
	case ECommand::InspectIr:
	{
		const auto requested = request.Entries.front();
		const auto entry = image.SelectionOwner(requested);
		const auto scope = options.Selective ? ERecoveryScope::Selection : ERecoveryScope::Image;
		const auto analysis = SourceAnalysis::ForEntries(image, std::span(&entry, 1), scope, options.Limits, options.Speculative);
		
		if (request.Kind == ECommand::InspectIr)
			RenderIr(image, entry, *analysis, stdout, request.Detailed);
		else
			RenderFunction(image, entry, requested, *analysis, stdout, request.Detailed);
			
		InspectSelection(image, request);
		return 0;
	}
	
	default:
		return RunCompilation(image, request);
}
```

## Initializers

Short initializers may remain on one line, always space curly brace initializers:

```cpp
Point point{ 10, 20 };
```

Do not write:

```cpp
Point point{10, 20};
```

When an initializer is split across lines, place the opening brace on its own line:

```cpp
ProjectInfo projectInfo
{
    id,
    displayName,
    createdUtc,
    modifiedUtc,
    KCurrentFormatVersion
};
```

Do not write:

```cpp
ProjectInfo projectInfo{
    id,
    displayName,
    createdUtc
};
```

The same rule applies to larger aggregate, container, and designated initializers.
For multiline designated initializers, put each field on its own line.

## Logical Spacing

Use blank lines to separate distinct logical groups.

Keep declarations with their immediate setup. Use a blank line before validation,
dispatch, or other work on the result.

Prefer:

```cpp
MyStruct value = {};
value.Field = 5;

DoStuff();
DoOtherStuff();

int count = 1;

for (;;)
{
    Process(count);
}

return;
```

Do not compress unrelated declarations and actions into one uninterrupted block.

Closely related declarations may remain together:

```cpp
const auto start = range.Start;
const auto end = range.End;
const auto duration = end - start;

PlayRange(start, end);
```

## Control Flow

Put a blank line before a control-flow statement when it follows other work, and a blank line after the complete control-flow unit before the next independent operation.

Prefer:

```cpp
PrepareState();

if (!IsValid())
{
    return;
}

CommitState();
```

Use braces for bodies with multiple statements or nested control flow. A body
with one simple statement may omit braces. Put the statement on the next line
and indent it one level. In an `if` chain, brace all arms if any arm needs
braces.

```cpp
if (!result)
    return std::unexpected(result.error());

for (const auto& entry : entries)
{
    if (entry.Enabled)
        Register(entry);
}
```

Write `else if` together when the branch directly tests another condition.
Keep associated branches attached:

```cpp
if (condition)
{
    HandleTrue();
}
else
{
    HandleFalse();
}

ContinueWork();
```

The same applies to:

- `if` / `else if` / `else`
- `for`
- `while`
- `do` / `while`
- `switch`
- `try` / `catch`

Do not insert blank lines mechanically after every opening brace or before every closing brace.

## Declarations Inside Control Flow

Declare the result before the control statement when it is used afterward or
when separating the operation from its check makes the flow clearer.

Prefer:

```cpp
auto result = LoadProject();

if (!result)
{
    return std::unexpected(result.error());
}
```

Use an initializer in the condition when it gives a short-lived local a useful
scope and the condition is easy to read:

```cpp
if (const auto size = FindKnownSize(record); size)
{
    RecordSize(*size);
}
```

Likewise, avoid declarations in loop conditions when a separate declaration is clearer.

Prefer:

```cpp
QLayoutItem* item = layout->takeAt(0);

while (item != nullptr)
{
    RemoveItem(item);

    item = layout->takeAt(0);
}
```

## Terminal Flow

Separate terminal control flow from preceding work when it is not the only statement in the block.

```cpp
Cleanup();

return;
```

This applies to:

- `return`
- `throw`
- `break`
- `continue`

## Lambda Arguments

Give lambdas a local variable and name when it precedes another argument. Put the
opening brace on its own line.

```cpp
const auto isEnabled = [](const Entry& entry)
{
    return entry.Enabled;
};

RegisterMatching(entries, isEnabled, limit);
```

An inline final argument is fine when the lambda is short and used only there.
Place its capture and parameter list on the same line as the preceding argument
when they fit.

```cpp
const bool hasEnabledEntry = std::ranges::any_of(entries, [](const Entry& entry)
{
    return entry.Enabled;
});
```

## Comments

- Open with a brief contract comment when a function or type has a non-obvious guarantee or caller obligation. Include only what callers need to use it correctly.
- Put short comments immediately above the logic they explain. Give the reason for a surprising choice or constraint, such as check order, ownership, ABI requirements, or fallback behavior.
- Use one sentence when it captures the constraint. For a longer explanation, keep the local comment focused on the invariant and link to the design document.
- Use names and blank lines to group related steps. Remove comments that repeat an identifier, the next operation, or a diagnostic. Update comments when their rationale changes.

```cpp
// An empty range at the end of the buffer is valid.
bool ContainsRange(const std::size_t bufferSize, const std::size_t offset, const std::size_t size)
{
    // Check the offset before subtracting to prevent unsigned underflow.
    if (offset > bufferSize)
    {
        return false;
    }

    return size <= bufferSize - offset;
}
```

For a multistage algorithm, put the comment at the transition where the order matters. This excerpt from function recovery explains why a guard at a jump cannot establish that its producing load is safe on every path.

```cpp
// Drain normal paths and dispatch recovery before seeding an unreached
// chained chunk.
ConvergeDispatchesAndChunks();

// A consumer guard cannot certify a producer on paths that bypass the
// consumer.
CertifyProducerReads();
```

The optional development formatter uses clang-format 22.1.3 and supplies its settings explicitly. Run it from the repository root. Add `--check` for a read-only comparison.

```powershell
python ByteShieldTools/FormatSources.py --clang-format "C:/Program Files/Microsoft Visual Studio/18/Community/VC/Tools/Llvm/x64/bin/clang-format.exe"
```

## General Principles

- Prefer clear, explicit code over compressed cleverness.
- Keep one concept under one authority.
- Avoid speculative abstractions.
- Keep functions focused, but do not fragment simple logic into excessive helper functions.
- Preserve external and persisted naming conventions where compatibility matters.
- Make ownership and lifetime visible.
- Keep related code together and unrelated work visually separated.
- Optimize for readability when scanning real implementation code, not for minimizing line count.
