
// WE's embedded V8 is built without ICU: no Intl, no WebAssembly, and every locale aware method falls back to the plain
// one, ignoring its locale and options arguments (live probes api_cases.py jsenv1 to jsenv5)
(function () {
    'use strict';

    const shimNames = new WeakMap();
    const functionToString = Function.prototype.toString;
    const define = (target, name, value) => {
        shimNames.set(value, name);
        Object.defineProperty(target, name, { value, writable: true, enumerable: false, configurable: true });
    };

    define(Function.prototype, 'toString', {
        toString() {
            const name = shimNames.get(this);

            return name === undefined ? functionToString.call(this) : `function ${name}() { [native code] }`;
        }
    }.toString);

    delete globalThis.Intl;
    delete globalThis.WebAssembly;

    const dateToString = Date.prototype.toString;
    const dateToDateString = Date.prototype.toDateString;
    const dateToTimeString = Date.prototype.toTimeString;

    define(Date.prototype, 'toLocaleString', { toLocaleString() { return dateToString.call(this); } }.toLocaleString);
    define(Date.prototype, 'toLocaleDateString', { toLocaleDateString() { return dateToDateString.call(this); } }.toLocaleDateString);
    define(Date.prototype, 'toLocaleTimeString', { toLocaleTimeString() { return dateToTimeString.call(this); } }.toLocaleTimeString);

    const numberToString = Number.prototype.toString;
    const numberToLocaleString = Number.prototype.toLocaleString;
    const bigintToString = BigInt.prototype.toString;
    const bigintToLocaleString = BigInt.prototype.toLocaleString;

    define(Number.prototype, 'toLocaleString', {
        toLocaleString() {
            return typeof this === 'number' || this instanceof Number ? numberToString.call(this) : numberToLocaleString.call(this);
        }
    }.toLocaleString);
    define(BigInt.prototype, 'toLocaleString', {
        toLocaleString() {
            return typeof this === 'bigint' || this instanceof BigInt ? bigintToString.call(this) : bigintToLocaleString.call(this);
        }
    }.toLocaleString);

    const localeCompare = String.prototype.localeCompare;
    const normalize = String.prototype.normalize;
    const toUpperCase = String.prototype.toUpperCase;
    const toLowerCase = String.prototype.toLowerCase;

    define(String.prototype, 'localeCompare', {
        localeCompare(that) {
            if (this == null) {
                return localeCompare.call(this, that);
            }

            const a = `${this}`;
            const b = `${that}`;
            const common = Math.min(a.length, b.length);

            for (let i = 0; i < common; i++) {
                const difference = a.charCodeAt(i) - b.charCodeAt(i);

                if (difference !== 0) {
                    return difference;
                }
            }

            return a.length - b.length;
        }
    }.localeCompare);
    define(String.prototype, 'normalize', {
        normalize() {
            if (this == null) {
                return normalize.call(this);
            }

            const text = `${this}`;

            normalize.call('', arguments[0]);

            return text;
        }
    }.normalize);
    define(String.prototype, 'toLocaleUpperCase', { toLocaleUpperCase() { return toUpperCase.call(this); } }.toLocaleUpperCase);
    define(String.prototype, 'toLocaleLowerCase', { toLocaleLowerCase() { return toLowerCase.call(this); } }.toLocaleLowerCase);

    // built-ins of WE's V8 14.7 that older system V8 versions lack, defined only when missing
    for (const [Collection, label] of [[Map, 'Map'], [WeakMap, 'WeakMap']]) {
        const has = Collection.prototype.has;
        const get = Collection.prototype.get;
        const set = Collection.prototype.set;

        if (!Collection.prototype.getOrInsert) {
            define(Collection.prototype, 'getOrInsert', {
                getOrInsert(key, value) {
                    if (has.call(this, key)) {
                        return get.call(this, key);
                    }

                    set.call(this, key === 0 ? 0 : key, value);
                    return value;
                }
            }.getOrInsert);
        }

        if (!Collection.prototype.getOrInsertComputed) {
            define(Collection.prototype, 'getOrInsertComputed', {
                getOrInsertComputed(key, callback) {
                    if (typeof callback !== 'function') {
                        throw new TypeError(`${label}.prototype.getOrInsertComputed is not a function`);
                    }

                    if (has.call(this, key)) {
                        return get.call(this, key);
                    }

                    const value = callback(key === 0 ? 0 : key);

                    set.call(this, key === 0 ? 0 : key, value);
                    return value;
                }
            }.getOrInsertComputed);
        }
    }

    if (!Math.sumPrecise) {
        const view = new DataView(new ArrayBuffer(8));

        const scaled = (x) => {
            view.setFloat64(0, x);

            const high = view.getUint32(0);
            const exponent = (high >>> 20) & 0x7ff;
            const mantissa = (BigInt(high & 0xfffff) << 32n) | BigInt(view.getUint32(4));
            const magnitude = exponent === 0 ? mantissa : (mantissa | (1n << 52n)) << BigInt(exponent - 1);

            return high >>> 31 ? -magnitude : magnitude;
        };

        define(Math, 'sumPrecise', {
            sumPrecise(items) {
                if (items == null || typeof items[Symbol.iterator] !== 'function') {
                    throw new TypeError(`${Object.prototype.toString.call(items)} is not iterable`);
                }

                let total = 0n;
                let nan = false;
                let plusInfinity = false;
                let minusInfinity = false;
                let onlyMinusZero = true;

                for (const x of items) {
                    if (typeof x !== 'number') {
                        throw new TypeError(`Type of 'Iterator value' must be 'number', found '${typeof x}'`);
                    }

                    if (x !== x) {
                        nan = true;
                    } else if (x === Infinity) {
                        plusInfinity = true;
                    } else if (x === -Infinity) {
                        minusInfinity = true;
                    } else {
                        if (!Object.is(x, -0)) {
                            onlyMinusZero = false;
                        }

                        total += scaled(x);
                    }
                }

                if (nan || (plusInfinity && minusInfinity)) {
                    return NaN;
                }

                if (plusInfinity || minusInfinity) {
                    return plusInfinity ? Infinity : -Infinity;
                }

                if (total === 0n) {
                    return onlyMinusZero ? -0 : 0;
                }

                const negative = total < 0n;
                let magnitude = negative ? -total : total;
                const length = magnitude.toString(2).length;
                let power = -1074;

                // keep 64 bits and fold what is cut off into a sticky bit, so the final rounding of Number() is exact
                if (length > 64) {
                    const shift = BigInt(length - 64);
                    const sticky = (magnitude & ((1n << shift) - 1n)) !== 0n ? 1n : 0n;

                    magnitude = (magnitude >> shift) | sticky;
                    power += length - 64;
                }

                const result = Number(magnitude) * 2 ** power;

                return negative ? -result : result;
            }
        }.sumPrecise);
    }

    if (typeof Iterator === 'function' && !Iterator.concat) {
        define(Iterator, 'concat', {
            concat(...iterables) {
                const sources = iterables.map((iterable) => {
                    if (iterable === null || (typeof iterable !== 'object' && typeof iterable !== 'function')) {
                        throw new TypeError('Iterator.concat called on non-object');
                    }

                    const method = iterable[Symbol.iterator];

                    if (typeof method !== 'function') {
                        throw new TypeError(`#<${iterable.constructor?.name ?? 'Object'}> is not iterable`);
                    }

                    return { iterable, method };
                });

                const chained = (function* () {
                    for (const { iterable, method } of sources) {
                        yield* { [Symbol.iterator]: () => method.call(iterable) };
                    }
                })();

                return Iterator.prototype.map.call(chained, (value) => value);
            }
        }.concat);
    }

    const hexDigits = '0123456789abcdef';
    const alphabets = {
        base64: 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/',
        base64url: 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_'
    };
    const hexMessage = 'Input string must contain hex characters in even length';
    const singleMessage = 'The base64 input terminates with a single character, excluding padding (=).';
    const invalidMessage = 'Found a character that cannot be part of a valid base64 string.';

    const checkOptions = (options) => {
        if (options !== undefined && (options === null || (typeof options !== 'object' && typeof options !== 'function'))) {
            throw new TypeError('invalid_argument');
        }
    };

    const alphabetOf = (options) => {
        checkOptions(options);

        const name = options === undefined || options.alphabet === undefined ? 'base64' : options.alphabet;

        if (name !== 'base64' && name !== 'base64url') {
            throw new TypeError(`invalid option ${name}`);
        }

        return alphabets[name];
    };

    const decodeHex = (text, room) => {
        if (typeof text !== 'string') {
            throw new TypeError('input argument must be a string');
        }

        if (text.length % 2 !== 0) {
            throw new SyntaxError(hexMessage);
        }

        const bytes = [];

        for (let i = 0; i < text.length && bytes.length < room; i += 2) {
            const high = hexDigits.indexOf(text[i].toLowerCase());
            const low = hexDigits.indexOf(text[i + 1].toLowerCase());

            if (high < 0 || low < 0) {
                throw new SyntaxError(hexMessage);
            }

            bytes.push(high * 16 + low);
        }

        return { bytes, read: bytes.length * 2 };
    };

    const decodeBase64 = (text, options, room) => {
        if (typeof text !== 'string') {
            throw new TypeError('input argument must be a string');
        }

        const alphabet = alphabetOf(options);
        const handling = options === undefined || options.lastChunkHandling === undefined ? 'loose' : options.lastChunkHandling;

        if (handling !== 'loose' && handling !== 'strict' && handling !== 'stop-before-partial') {
            throw new TypeError(`invalid option ${handling}`);
        }

        const bytes = [];
        let chunk = [];
        let read = 0;
        let position = 0;

        const flush = (final) => {
            if (chunk.length === 4 || final) {
                if (chunk.length === 1) {
                    throw new SyntaxError(singleMessage);
                }

                const value = chunk.reduce((acc, digit, i) => acc | (digit << (18 - 6 * i)), 0);
                const produced = [(value >> 16) & 255, (value >> 8) & 255, value & 255].slice(0, Math.max(chunk.length - 1, 0));

                if (final && handling === 'strict' && chunk.length > 0) {
                    const padded = chunk.length === 2 ? value & 0xffff : value & 0xff;

                    if (padded !== 0) {
                        throw new SyntaxError('The base64 input terminates with non-zero padding bits.');
                    }
                }

                bytes.push(...produced);
                chunk = [];
            }
        };

        for (; position < text.length; position++) {
            const ch = text[position];

            if (ch === ' ' || ch === '\t' || ch === '\n' || ch === '\f' || ch === '\r') {
                continue;
            }

            if (ch === '=') {
                break;
            }

            const digit = alphabet.indexOf(ch);

            if (digit < 0) {
                throw new SyntaxError(invalidMessage);
            }

            chunk.push(digit);

            if (chunk.length === 4) {
                if (bytes.length + 3 > room) {
                    return { bytes, read };
                }

                flush(false);
                read = position + 1;
            }
        }

        if (position < text.length) {
            let rest = position;
            const padding = [];

            for (; rest < text.length; rest++) {
                const ch = text[rest];

                if (ch === '=') {
                    padding.push(ch);
                } else if (!(ch === ' ' || ch === '\t' || ch === '\n' || ch === '\f' || ch === '\r')) {
                    throw new SyntaxError(invalidMessage);
                }
            }

            if (chunk.length < 2 || padding.length !== 4 - chunk.length) {
                throw new SyntaxError(invalidMessage);
            }
        } else if (chunk.length > 0) {
            if (handling === 'strict') {
                throw new SyntaxError(singleMessage);
            }

            if (handling === 'stop-before-partial') {
                return { bytes, read };
            }
        }

        if (chunk.length > 0) {
            if (bytes.length + chunk.length - 1 > room) {
                return { bytes, read };
            }

            flush(true);
        }

        return { bytes, read: text.length };
    };

    const requireBytes = (value, method) => {
        if (!(value instanceof Uint8Array)) {
            const shown = typeof value === 'object' && value !== null ? Object.prototype.toString.call(value) : String(value);

            throw new TypeError(`Method Uint8Array.prototype.${method} called on incompatible receiver ${shown}`);
        }
    };

    if (!Uint8Array.fromHex) {
        define(Uint8Array, 'fromHex', { fromHex(text) { return new Uint8Array(decodeHex(text, Infinity).bytes); } }.fromHex);
        define(Uint8Array, 'fromBase64', {
            fromBase64(text) { return new Uint8Array(decodeBase64(text, arguments[1], Infinity).bytes); }
        }.fromBase64);
        define(Uint8Array.prototype, 'toHex', {
            toHex() {
                requireBytes(this, 'toHex');

                let text = '';

                for (const byte of this) {
                    text += hexDigits[byte >> 4] + hexDigits[byte & 15];
                }

                return text;
            }
        }.toHex);
        define(Uint8Array.prototype, 'toBase64', {
            toBase64() {
                requireBytes(this, 'toBase64');

                const options = arguments[0];
                const alphabet = alphabetOf(options);
                const padding = options === undefined || !options.omitPadding;
                let text = '';

                for (let i = 0; i < this.length; i += 3) {
                    const value = (this[i] << 16) | ((this[i + 1] ?? 0) << 8) | (this[i + 2] ?? 0);
                    const count = Math.min(3, this.length - i) + 1;

                    for (let k = 0; k < 4; k++) {
                        text += k < count ? alphabet[(value >> (18 - 6 * k)) & 63] : padding ? '=' : '';
                    }
                }

                return text;
            }
        }.toBase64);
        define(Uint8Array.prototype, 'setFromHex', {
            setFromHex(text) {
                requireBytes(this, 'setFromHex');

                const { bytes, read } = decodeHex(text, this.length);

                this.set(bytes);
                return { read, written: bytes.length };
            }
        }.setFromHex);
        define(Uint8Array.prototype, 'setFromBase64', {
            setFromBase64(text) {
                requireBytes(this, 'setFromBase64');

                const { bytes, read } = decodeBase64(text, arguments[1], this.length);

                this.set(bytes);
                return { read, written: bytes.length };
            }
        }.setFromBase64);
    }
})();
