"""A long test cut into parts, each a test of its own (V1.21.1, the user's
"on doit absolument trouver une solution pour accélérer"), so that
scripts/tests_paralleles.py can give them to different processes.

Part k of n takes the items k, k + n, k + 2n... of the same list: together
the parts take every item once, in the list's order. A loop over a
module's FAULTS keeps its meaning: each rule is still taken out once, and
each must still be noticed.
"""


def part(items, number, parts):
    """The items of part `number` (from 0) of `parts`."""
    if not 0 <= number < parts:
        raise ValueError("part %d of %d" % (number, parts))
    return list(items)[number::parts]
