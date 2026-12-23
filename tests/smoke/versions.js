// M1 smoke: the binary starts and reports what it is.
'use strict';
console.log(process.version, process.platform, process.arch,
            'v8', process.versions.v8, 'uv', process.versions.uv);
if (process.platform !== 'linux' || process.arch !== 'x64') process.exit(1);
