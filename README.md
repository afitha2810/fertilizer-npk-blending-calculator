# fertilizer-npk-blending-calculator
Calculate urea, DAP, MOP, and filler weights for custom N-P-K fertilizer blends in C—with feasibility checks, costing, bag planning, and saved recipes.
# Fertilizer NPK Blending Calculator

A menu-driven C program for custom N-P-K fertilizer blend calculation, feasibility checking, costing, bag planning, and recipe storage.

## Features
- Target input as a **grade** (e.g., `10-26-26`) or a **ratio + total nutrient %** (e.g., `2:1:1` at `20%`)
- Accounts for nitrogen supplied by DAP and checks blend feasibility
- Cost breakdown (per batch, per kg, per bag, and per kg of nutrient)
- Finished-blend and raw-material bag planning
- Persistent binary recipe database (`npk_recipes.dat`) with search, scaling, cost ranking, deletion, and text report export

## Compile & Run
```bash
gcc npk_blend.c -o npk_blend -lm
./npk_blend
