// node:sqlite: an in-memory database with a write and a read.
'use strict';
const assert = require('node:assert');
const { DatabaseSync } = require('node:sqlite');

const db = new DatabaseSync(':memory:');
db.exec('CREATE TABLE t (id INTEGER PRIMARY KEY, name TEXT)');
db.exec("INSERT INTO t (name) VALUES ('alpha'), ('beta')");
const rows = db.prepare('SELECT id, name FROM t ORDER BY id').all();
assert.deepStrictEqual(rows.map((r) => ({ ...r })), [{ id: 1, name: 'alpha' }, { id: 2, name: 'beta' }]);
db.close();
console.log('sqlite: ok');
