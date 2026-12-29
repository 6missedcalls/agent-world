#pragma once

#include <string_view>

namespace agent_world::markdown::fixtures {

inline constexpr std::string_view table = R"md(| Feature | State | Count |
| :--- | :---: | ---: |
| **Apples** \| pears | *ready* | ~~42~~ |
| [Source](src/main.cpp#L2) | `a\|b` | 7 |
| [**Docs**](https://example.org/help?q=1&amp;b=2) | | 100 |
| Short | pending |
| Long | averylongunbrokenidentifierthatshouldwrapinsideonecellwithoutclippingorlosingthelastcharacter | 10 |
| Prose | Several words that should wrap naturally when a conversation is narrow. | 9 |)md";

inline constexpr std::string_view blocks = R"md(# Overview #

Subtitle
--------

3. **First**
   - [x] Finished
   - [ ] Pending
     1. Inner
4. Second

> Quoted *idea*
>
> > Nested **thought**

***

~~~~cpp
int answer = 42; // **literal**
```
a | b
~~~~

***Both*** and ~~old~~ and [*link*](https://example.org/a_(b)) and `x*y`.)md";

inline constexpr std::string_view stream = R"md(## Live

| Feature | State | Count |
| :--- | :---: | ---: |
| **Apples** \| pears | *ready* | 42 |
| [Docs](https://example.org) | `x\|y` | 3 |
```cpp
literal **text**
```

- [x] Done)md";

inline constexpr std::string_view wide = R"md(A | B | C | D | E | F | G | H | I | J
---|---|---|---|---|---|---|---|---|---
one | two | three | four | five | six | seven | eight | nine | ten)md";

}  // namespace agent_world::markdown::fixtures
