# C++ Coding Style Guide

Apply these conventions to C++ source files, headers, and tests. Preserve the spelling required by external APIs and file formats.

## Naming

| Construct | Convention | Examples |
|---|---|---|
| Classes, structs, aliases, concepts, templates, namespaces | `UpperCamelCase` | `FileInfo`, `BufferPool` |
| Enum types | `EUpperCamelCase` | `EConnectionState`, `ELogLevel` |
| Enum values | `UpperCamelCase` | `EConnectionState::Connected` |
| Functions and methods | `UpperCamelCase` | `LoadFile()`, `ValidateMetadata()` |
| Public struct/data fields | `UpperCamelCase` | `DisplayName`, `CreatedUtc` |
| Private/protected members | `UpperCamelCase_` | `State_`, `ActiveFile_` |
| Parameters and local variables | `lowerCamelCase` | `fileInfo`, `displayName` |
| Named constants | `KUpperCamelCase` | `KMaxBlocks`, `KCurrentFormatVersion` |

Treat initialisms as words inside identifiers. Use `FileId`, `CreatedUtc`, `HttpClient`, and `JsonParser`.
Keep the original spelling of names defined by external libraries.

## Files and Directories

First-party C++ files, nested source directories, and primary named directories use `UpperCamelCase`. Any non-nested directories such as src, docs, etc. should use lower case.

```text
docs/
	Documentation.md
ProjectName/
	SomeFile.txt
src/
	Utilities/
		BufferPool.h
		BufferPool.cpp
```

Do not rename third-party files or persisted interfaces merely to match source style.

## Indentation and Braces

- Indent each level with one tab. Set tab stops to four columns.
- Put the opening brace of a function or control-flow block on its own line, aligned with the declaration or control keyword.
- Align the closing brace with the opening brace.

## Pointers, References and Const

Attach `*`, `&`, and `&&` to the type in declarations. Put `const` before the type
it qualifies. When the pointer itself is constant, put that `const` after the `*`.

```cpp
const Entry& entry = entries.front();
const Entry* current = &entry;
const Entry* const first = current;
```

## Function Parameters, Calls and Statements

Keep each parameter list, call argument list, and control statement header on one line.
This applies to declarations, definitions, calls, and conditions, even when they are long.
Use a short named local to simplify a complex argument. Never wrap at an argument boundary.

Use one space between a control keyword and its opening parenthesis. Leave no spaces
just inside the parentheses. Write range-based loops as `for (const auto& item : items)`
with one space on each side of the colon.

Keep the entire ternary expression on one line with spaces around `?` and `:`.
Use named locals or an `if` statement if the expression becomes difficult to read.

```cpp
bool CopyBytes(const std::span<const std::byte> source, const std::size_t offset, const std::span<std::byte> destination);

const auto destination = output.first(count);

if (!CopyBytes(input, offset, destination))
	return false;
```

## Switch Statement Cases

Indent each `case` and `default` label one level from `switch`. Start the body on the next
line. Enclose a multiline body in braces. Keep labels that share a body together.

```cpp
switch (character)
{
	case ' ':
	case '\t':
		return true;

	case '\n':
	{
		++lineNumber;
		column = 0;
		return true;
	}

	default:
		return false;
}
```

## Initializers

Short initializers may remain on one line. Put a space inside each brace around the values.

```cpp
Point point{ 10, 20 };
```

Avoid this form.

```cpp
Point point{10, 20};
```

When an initializer is split across lines, place the opening brace on its own line.

```cpp
FileInfo fileInfo
{
	id,
	displayName,
	createdUtc
};
```

Avoid this form.

```cpp
FileInfo fileInfo{
	id,
	displayName,
	createdUtc
};
```

The same rule applies to larger aggregate, container, and designated initializers.
For multiline designated initializers, put each field on its own line.

## Logical Spacing

Keep related declarations together when each is initialized on one line.
This includes consecutive lookups and initializers that use an earlier variable.

```cpp
const auto directory = OpenDirectory(path);
const auto input = directory.Find(inputName);
const auto output = directory.Find(outputName);
```

If assignment or setup takes another statement, keep it directly below the
declaration. Leave one blank line after the setup before the next declaration
or independent operation. Group each object's setup separately.

```cpp
Options inputOptions;
inputOptions.Limit = 5;

Options outputOptions;
outputOptions.SetLimit(10);

const auto input = directory.Find(inputName);
const auto output = directory.Find(outputName);

if (!Validate(input, output))
	return false;

Copy(input, inputOptions, output, outputOptions);

return true;
```

Separate unrelated groups with one blank line. Leave a blank line before
validation or dispatch, even when the preceding declarations fit on one line each.

## Control Flow

Separate a control-flow statement from preceding work with a blank line, except for
the compact bodies described under Terminal Flow. Leave a blank line after the
complete control-flow unit before the next independent operation.

```cpp
PrepareState();

if (!IsValid())
	return;

CommitState();
```

Omit braces around a guard clause whose only statement is an early `return`.
Put the return on the next line, indented one level. A body with another single
simple statement may omit braces as well.

Use braces for bodies with multiple statements or nested control flow. In an
`if` chain, brace all arms if any arm needs braces.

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
Keep associated branches attached.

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

Apply these rules to the following constructs.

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

```cpp
auto result = LoadFile();

if (!result)
	return std::unexpected(result.error());
```

Use an initializer in the condition when it gives a short-lived local a useful
scope and the condition is easy to read.

```cpp
if (const auto size = FindKnownSize(record); size)
{
	RecordSize(*size);
}
```

Likewise, avoid declarations in loop conditions when a separate declaration is clearer.

```cpp
Item* item = queue.Pop();

while (item != nullptr)
{
	Process(*item);

	item = queue.Pop();
}
```

## Terminal Flow

Normally, leave a blank line before `return`, `throw`, `break`, or `continue` when it
follows other work.

```cpp
Cleanup();

return;
```

**Compact bodies are an exception.** When a short branch, loop body, or switch
case performs one action and exits, keep those lines together. Judge by the
number of logical steps, without imposing a line limit.

```cpp
if (useMask)
{
	result.Value = a & b;
	return;
}

switch (result.Status)
{
	case EReadStatus::Missing:
	{
		error = "File not found.";
		break;
	}

	default:
		break;
}
```

A short body can still contain distinct steps. Keep a declaration and its
setup together, then separate the next operation and the final exit as usual.

```cpp
if (useDefaults)
{
	Options options;
	options.Limit = 4;

	ApplyOptions(options);

	return;
}
```

## Lambda Arguments

Assign a lambda to a named local when another argument follows it. Put the lambda's
opening brace on its own line.

```cpp
const auto isEnabled = [](const Entry& entry)
{
	return entry.Enabled;
};

RegisterMatching(entries, isEnabled, limit);
```

An inline final argument is fine when the lambda is short and used only there.
Keep its capture and parameter list on the same line as the preceding argument
when they fit.

```cpp
const bool hasEnabledEntry = std::ranges::any_of(entries, [](const Entry& entry)
{
	return entry.Enabled;
});
```

## Comments

Use frequent, short comments in plain English throughout first-party code, including tests.
Explain why a decision matters, what could go wrong, or what the caller can rely on.
Use a technical term when it makes the explanation more precise. For example,
"unsigned underflow" names the exact risk behind a bounds check.

- Put a brief contract above a function or type when callers need to know a guarantee, side effect, or requirement. Place it above the template declaration when present.
- Inside a function, comment each distinct decision whose reason is easy to miss. Several comments in a short function are appropriate when each explains a different choice.
- Put each `//` comment on its own line immediately above the relevant statement or block, at the same indentation. Put any separating blank line before the comment.
- Usually write one complete sentence. Use a second sentence when needed to explain a consequence. Link to a design note for longer background.
- In tests, explain why a setup is unusual or which regression an expectation catches.
- Leave self-explanatory operations alone. Skip comments that repeat a name, operation, or error message. Revise comments when the behavior changes.

This helper illustrates the preferred frequency and placement. The contract explains
what callers can rely on. The local comments explain the check order and the choice
of copy operation.

```cpp
// Copies exactly destination.size() bytes. A failed bounds check leaves the destination unchanged.
bool CopyBytes(const std::span<const std::byte> source, const std::size_t offset, const std::span<std::byte> destination)
{
	// Check the offset before subtracting to prevent unsigned underflow.
	if (offset > source.size() || destination.size() > source.size() - offset)
		return false;

	// An empty span can have a null data pointer.
	if (destination.empty())
		return true;

	// The caller may be moving bytes within the same buffer.
	std::memmove(destination.data(), source.data() + offset, destination.size());

	return true;
}
```

In a test, put the reason for choosing a boundary value next to the case that exercises it.

```cpp
// An empty copy can start exactly at the end of the source.
const bool copied = CopyBytes(source, source.size(), {});

assert(copied);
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
