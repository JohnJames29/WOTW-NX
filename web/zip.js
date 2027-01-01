// Barnyard-NX installer: uncompressed ("stored") ZIP writer.
// The archive is a Blob made of small header buffers and the selected File objects themselves, so the browser streams
// file contents from disk when the ZIP is saved instead of holding the whole package in memory.
// SPDX-License-Identifier: MIT
'use strict';

const CRC_TABLE = ( () => {
	const t = new Uint32Array( 256 );
	for ( let n = 0; n < 256; n++ ) {
		let c = n;
		for ( let k = 0; k < 8; k++ ) c = c & 1 ? 0xEDB88320 ^ ( c >>> 1 ) : c >>> 1;
		t[n] = c >>> 0;
	}
	return t;
} )();

function crc32Update( crc, bytes ) {
	let c = crc ^ 0xFFFFFFFF;
	for ( let i = 0; i < bytes.length; i++ ) c = CRC_TABLE[( c ^ bytes[i] ) & 0xFF] ^ ( c >>> 8 );
	return ( c ^ 0xFFFFFFFF ) >>> 0;
}

const CHUNK = 8 << 20;

// CRC-32 of a Blob, read in chunks. onBytes( n ) reports progress.
async function crc32Blob( blob, onBytes ) {
	let crc = 0;
	for ( let pos = 0; pos < blob.size; pos += CHUNK ) {
		const part = new Uint8Array( await blob.slice( pos, pos + CHUNK ).arrayBuffer() );
		crc = crc32Update( crc, part );
		if ( onBytes ) onBytes( part.length );
	}
	return crc;
}

class ZipBuilder {
	constructor() { this.parts = []; this.central = []; this.offset = 0; this.count = 0; }

	// name: path inside the archive with '/' separators; blob: File or Blob; crc: its CRC-32.
	add( name, blob, crc ) {
		const nameBytes = new TextEncoder().encode( name );
		const size = blob.size;
		if ( size >= 0xFFFFFFFF || this.offset + size + 30 + nameBytes.length >= 0xFFFFFFFF )
			throw new Error( 'The ZIP package would exceed 4 GB. Select only the game installation and keep unrelated backups outside it. Your originals are unchanged.' );
		const DOS_TIME = 0, DOS_DATE = ( ( 2026 - 1980 ) << 9 ) | ( 1 << 5 ) | 1;

		const local = new DataView( new ArrayBuffer( 30 ) );
		local.setUint32( 0, 0x04034B50, true );
		local.setUint16( 4, 20, true );      // version needed
		local.setUint16( 6, 0x0800, true );  // UTF-8 names
		local.setUint16( 8, 0, true );       // stored
		local.setUint16( 10, DOS_TIME, true );
		local.setUint16( 12, DOS_DATE, true );
		local.setUint32( 14, crc, true );
		local.setUint32( 18, size, true );
		local.setUint32( 22, size, true );
		local.setUint16( 26, nameBytes.length, true );
		local.setUint16( 28, 0, true );

		const cen = new DataView( new ArrayBuffer( 46 ) );
		cen.setUint32( 0, 0x02014B50, true );
		cen.setUint16( 4, 20, true );
		cen.setUint16( 6, 20, true );
		cen.setUint16( 8, 0x0800, true );
		cen.setUint16( 10, 0, true );
		cen.setUint16( 12, DOS_TIME, true );
		cen.setUint16( 14, DOS_DATE, true );
		cen.setUint32( 16, crc, true );
		cen.setUint32( 20, size, true );
		cen.setUint32( 24, size, true );
		cen.setUint16( 28, nameBytes.length, true );
		cen.setUint32( 42, this.offset, true );

		this.parts.push( local.buffer, nameBytes, blob );
		this.central.push( cen.buffer, nameBytes );
		this.offset += 30 + nameBytes.length + size;
		this.count++;
		if ( this.count >= 0xFFFF ) throw new Error( 'Too many files for a ZIP package. Select only the game installation.' );
	}

	finish() {
		const cenSize = this.central.reduce( ( n, p ) => n + p.byteLength, 0 );
		const end = new DataView( new ArrayBuffer( 22 ) );
		end.setUint32( 0, 0x06054B50, true );
		end.setUint16( 8, this.count, true );
		end.setUint16( 10, this.count, true );
		end.setUint32( 12, cenSize, true );
		end.setUint32( 16, this.offset, true );
		return new Blob( [ ...this.parts, ...this.central, end.buffer ], { type: 'application/zip' } );
	}
}

export { ZipBuilder, crc32Blob, crc32Update };
