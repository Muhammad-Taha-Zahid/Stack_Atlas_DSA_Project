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

## full_KK.bin and short_KK.bin (KK = barrel number)

The inverted index is split into barrels of wordID ranges. `barrels.txt` lists the ranges, and
every barrel gets two tiers, both written by pass 3 in the output folder:

- `full_KK.bin`: every hit of every word of the barrel
- `short_KK.bin`: only the title and tag hits, documents without such a hit are left out, and a word that never appears in a title or tag has no block at all

Each file holds one VarInt + delta-encoded block per word, in wordID order (terminated by block byte length from `.idx` / `lexicon.txt`). For each posting in the sorted doclist:

| field | encoding |
| --- | --- |
| docID_delta | base-128 VarInt (`docID[0]` for first posting, `docID[i] - docID[i-1]` thereafter) |
| hitCount | base-128 VarInt |
| hitCount x hit | uint16 little-endian each |

Entries inside a block are sorted by docID. This makes it possible to merge two words in one pass for AND queries.
Barrels with no words get no files.

## full_KK.idx and short_KK.idx

Offset table of the same tier and barrel. One fixed 16 byte entry per word, in wordID order.

| field | size |
| --- | --- |
| wordID | uint32 |
| offset | uint64, byte position of the word block inside the matching .bin file |
| length | uint32, byte length of the word block |

The same offsets are copied into `lexicon.txt`, so a query does not need to read the .idx files.
A lookup seeks to offset in the .bin file and reads length bytes. The whole file is never loaded.

## barrels.txt

One line per inverted barrel, tab separated, `#` starts the header line:

    barrelID  firstWordID  endWordID  numWords  postings

A barrel holds wordIDs firstWordID to endWordID-1 (end is exclusive). Barrels are balanced by the number of postings, not by the number of words.

## lexicon.txt

One line per word, tab separated:

    word  wordID  docFreq  barrelID  offset  length  shortOffset  shortLength

barrelID is the inverted barrel of the word. offset and length point to the word block in `full_BB.bin`,
shortOffset and shortLength point to its block in `short_BB.bin`. A length of 0 means the word has no block in that tier.
A 6 column file from Deliverable 2 can still be loaded.
