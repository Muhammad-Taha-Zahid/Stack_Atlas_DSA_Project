# Output file formats

All numbers are binary, native byte order (little endian on x86), with no padding.
Every file below is written under the output folder (default `output/`).

## hit (2 bytes)

| bits | meaning |
| --- | --- |
| 15 to 13 | field type (3 bits, see field.hpp) |
| 12 to 0 | word position (13 bits), token index inside its field, starts at 0, capped at 8191 |

## forward_XX.bin (XX = 00 to 63)

The forward index is split into 64 barrels. Word IDs 0 to V-1 are cut into 64 equal ranges, so a word always lands in the same barrel.

For every document that has at least one word in the barrel:

| field | size |
| --- | --- |
| docID | uint32 |
| numWords | uint32 |
| then numWords entries of: wordID | uint32 |
| numHits | uint16 |
| numHits x hit | uint16 each |

Words are sorted by wordID. Hits are sorted (field first, then position).

## inverted/inv_XX.bin

One file per barrel, written by pass 3. It holds one block per word, in wordID order.

| field | size |
| --- | --- |
| docCount | uint32 |
| then docCount entries of: docID | uint32 |
| hitCount | uint16 |
| hitCount x hit | uint16 each |

Entries inside a block are sorted by docID. This makes it possible to merge two words in one pass for AND queries.

## inverted/inv_XX.idx

Offset table of the same barrel. One fixed 16 byte entry per word, in wordID order.

| field | size |
| --- | --- |
| wordID | uint32 |
| offset | uint64, byte position of the word block inside inv_XX.bin |
| length | uint32, byte length of the word block |

A lookup reads the entry, seeks to offset in inv_XX.bin and reads length bytes. The whole file is never loaded.

## lexicon.txt

One line per word, tab separated:

    word  wordID  docFreq  barrelID  offset  length

barrelID, offset and length point to the word block in inverted/inv_BB.bin. If length is 0, the word has no posting list.

## Note

The README overview lists inverted.bin and inverted.idx as single files. The code writes one pair per barrel (inv_00 to inv_63) inside output/inverted/. Offsets are relative to their own barrel file.