# Test sample

`Posts_sample.xml.gz` holds the first 19,991 rows of `Posts.xml` from the Software
Engineering Stack Exchange data dump (31 December 2025 release). Those rows give
1,769 questions with their answers. The online demo and the automated tests use it.

**Licence and attribution.** The content was written by Stack Exchange users and is
licensed under Creative Commons Attribution-ShareAlike (CC BY-SA 2.5, 3.0 or 4.0;
each row's `ContentLicense` attribute gives its version). Source:
https://softwareengineering.stackexchange.com. Any reuse must keep this attribution
and the same licence.

The full dump is **not** stored in this repository (see the main README for how to
download it).

## Ten-site sample

`data/sample/dump/<site>/Posts.xml.gz` (created by `python tools/make_sample.py`) holds a few hundred
threads from each of the ten sites (cs, softwareengineering, biology, chemistry, history, philosophy,
law, academia, travel, cooking): the best-scored questions that have an answer, each with its accepted
answer and up to two more top-scored answers. The rows are copied unchanged from the 31 December 2025
dump, so the same CC BY-SA licence and attribution apply. Build it with `./stackatlas build data/sample/dump`.
The online demo uses this sample.
