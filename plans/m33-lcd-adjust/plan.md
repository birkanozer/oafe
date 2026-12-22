# m33 plan

Spec: [design.md](design.md). Rough estimate: 1 to 2 h of work plus a short bench; not measured.

- [ ] **t01 states** in `UiController` (Axes, Step, Move), options without the Step row. Native tests: every cell of the
  behaviour table, STOP while moving in each case, FOCUS lost in each state, no `MoveAngle` action from Axes or Step.
- [ ] **t02 screens and texts**: inverted lines, three footers within the line width in all five languages.
- [ ] **t03 docs**: LCD images rendered again, the Drive LCD Guide and Field Reference.
- [ ] **t04 bench** (Drive flash, asked for when due): both turn directions, step change between moves, STOP during a move,
  the options and back.
