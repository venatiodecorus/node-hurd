// Intl with full ICU data, including Intl.Segmenter.
'use strict';
const assert = require('node:assert');

const date = new Date(Date.UTC(2026, 0, 15));
const de = new Intl.DateTimeFormat('de-DE', { dateStyle: 'medium', timeZone: 'UTC' }).format(date);
assert(de.includes('15.01.2026'), `de-DE date: ${de}`);
const cn = new Intl.NumberFormat('de-DE').format(1234.5);
assert.strictEqual(cn, '1.234,5');
const words = [...new Intl.Segmenter('en', { granularity: 'word' }).segment('hello world')]
  .filter((s) => s.isWordLike).map((s) => s.segment);
assert.deepStrictEqual(words, ['hello', 'world']);
console.log(`intl: ok (${de}, ${cn}, segmenter)`);
