//! OPCR chunk payload primitives. No game, allocator or filesystem objects cross
//! the language boundary; callers supply immutable data and decode buffers.
//! Encoding returns a view of per-thread owned scratch, valid until the next
//! encoding call on that thread (or thread exit).
use std::cell::RefCell;
use std::mem::{align_of, size_of};
use std::slice;

const MAX_VOXELS: usize = 1 << 20; // fixed production chunk is 32^3
const RLE: u32 = 0;
const RAW: u32 = 1;
const INVALID: u32 = 2;

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct Encoded {
    pub data: *const u8,
    pub len: usize,
    pub status: u32,
}
impl Encoded {
    fn empty(status: u32) -> Self {
        Self { data: std::ptr::null(), len: 0, status }
    }
}

thread_local! {
    static ENCODE_SCRATCH: RefCell<Vec<u8>> = const { RefCell::new(Vec::new()) };
}

// Caller guarantees a valid allocation for the stated lifetime. Reject null
// nonempty, misaligned, or impossible ranges before creating the Rust slice.
unsafe fn read_slice<'a, T>(ptr: *const T, n: usize) -> Option<&'a [T]> {
    if n == 0 { return Some(&[]); }
    if ptr.is_null() || (ptr as usize) % align_of::<T>() != 0 ||
        n > isize::MAX as usize / size_of::<T>() {
        return None;
    }
    (ptr as usize).checked_add(n * size_of::<T>())?;
    Some(unsafe { slice::from_raw_parts(ptr, n) })
}

struct Encoder<'a> {
    out: &'a mut Vec<u8>,
    limit: usize,
    value: u16,
    pending: usize,
}
impl<'a> Encoder<'a> {
    fn new(out: &'a mut Vec<u8>, count: usize) -> Option<Self> {
        if count == 0 || count > MAX_VOXELS { return None; }
        let limit = count.checked_mul(2)?;
        out.clear();
        if out.try_reserve((limit / 8 + 16).min(limit)).is_err() { return None; }
        Some(Self { out, limit, value: 0, pending: 0 })
    }
    fn emit(&mut self, value: u16, mut n: usize) -> u32 {
        while n > 0 {
            // Exact legacy choice: RLE must be strictly shorter than raw.
            if self.out.len() + 4 >= self.limit { return RAW; }
            if self.out.capacity() - self.out.len() < 4 &&
                self.out.try_reserve(4).is_err() { return INVALID; }
            let run = n.min(u16::MAX as usize);
            self.out.extend_from_slice(&value.to_ne_bytes());
            self.out.extend_from_slice(&(run as u16).to_le_bytes());
            n -= run;
        }
        RLE
    }
    fn append(&mut self, id: u16, n: usize) -> u32 {
        if self.pending != 0 && self.value != id {
            let code = self.emit(self.value, self.pending);
            if code != RLE { return code; }
            self.pending = 0;
        }
        self.value = id;
        self.pending += n;
        RLE
    }
    fn finish(&mut self) -> u32 { self.emit(self.value, self.pending) }
}

fn packed_words<const BITS: u32>(enc: &mut Encoder, palette: &[u16], words: &[u64], count: usize) -> u32 {
    let per = 64 / BITS;
    let mask = (1u64 << BITS) - 1;
    let repeated = u64::MAX / mask;
    let mut remaining = count;
    for &input in words {
        let mut word = input;
        let mut left = remaining.min(per as usize) as u32;
        remaining -= left as usize;
        while left != 0 {
            let index = (word & mask) as usize;
            let Some(&value) = palette.get(index) else { return INVALID; };
            let diff = word ^ ((index as u64) * repeated);
            let run = left.min(diff.trailing_zeros() / BITS);
            let code = enc.append(value, run as usize);
            if code != RLE { return code; }
            if run == left { break; }
            word >>= run * BITS;
            left -= run;
        }
    }
    enc.finish()
}

fn encode_packed(out: &mut Vec<u8>, bits: u32, palette: &[u16], words: &[u64], count: usize) -> u32 {
    if palette.is_empty() { return INVALID; }
    let Some(mut enc) = Encoder::new(out, count) else { return INVALID; };
    if bits == 0 { return enc.emit(palette[0], count); }
    if !matches!(bits, 1 | 2 | 4 | 8 | 16) { return INVALID; }
    if words.len() != count.div_ceil((64 / bits) as usize) { return INVALID; }
    match bits {
        1 => packed_words::<1>(&mut enc, palette, words, count),
        2 => packed_words::<2>(&mut enc, palette, words, count),
        4 => packed_words::<4>(&mut enc, palette, words, count),
        8 => packed_words::<8>(&mut enc, palette, words, count),
        16 => packed_words::<16>(&mut enc, palette, words, count),
        _ => INVALID,
    }
}
fn encode_flat(out: &mut Vec<u8>, flat: &[u16]) -> u32 {
    let Some(mut enc) = Encoder::new(out, flat.len()) else { return INVALID; };
    let mut i = 0;
    while i < flat.len() {
        let value = flat[i];
        let mut n = 1;
        while i + n < flat.len() && flat[i + n] == value && n < u16::MAX as usize { n += 1; }
        let code = enc.emit(value, n);
        if code != RLE { return code; }
        i += n;
    }
    RLE
}
fn in_scratch(f: impl FnOnce(&mut Vec<u8>) -> u32) -> Encoded {
    ENCODE_SCRATCH.try_with(|cell| {
        let Ok(mut out) = cell.try_borrow_mut() else { return Encoded::empty(INVALID); };
        let status = f(&mut out);
        if status != RLE { out.clear(); return Encoded::empty(status); }
        Encoded { data: out.as_ptr(), len: out.len(), status }
    }).unwrap_or_else(|_| Encoded::empty(INVALID))
}

/// # Safety
/// The input pointers/lengths describe readable, appropriately aligned live
/// arrays. They do not reference the encoder's scratch.
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_encode_packed(
    bits: u32, palette: *const u16, palette_len: usize,
    words: *const u64, words_len: usize, count: usize,
) -> Encoded {
    let Some(palette) = (unsafe { read_slice(palette,palette_len) }) else { return Encoded::empty(INVALID); };
    let Some(words) = (unsafe { read_slice(words,words_len) }) else { return Encoded::empty(INVALID); };
    in_scratch(|out| encode_packed(out,bits,palette,words,count))
}

/// # Safety
/// The input describes a readable live array and does not alias scratch.
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_encode_flat(flat: *const u16, count: usize) -> Encoded {
    let Some(flat) = (unsafe { read_slice(flat,count) }) else { return Encoded::empty(INVALID); };
    in_scratch(|out| encode_flat(out,flat))
}

fn decode_blocks(src: &[u8], rle: bool, wide: bool, dest: &mut [u16]) -> bool {
    if !rle {
        if src.len() != dest.len() * if wide { 2 } else { 1 } { return false; }
        if wide {
            // OPCR's original wide IDs are copied in native byte order.
            unsafe { std::ptr::copy_nonoverlapping(src.as_ptr(),dest.as_mut_ptr().cast::<u8>(),src.len()); }
        } else {
            for (d,&s) in dest.iter_mut().zip(src) { *d = u16::from(s); }
        }
        return true;
    }
    let width = if wide { 2 } else { 1 };
    let entry = width + 2;
    if src.len() % entry != 0 { return false; }
    let mut written = 0usize;
    for s in src.chunks_exact(entry) {
        let value = if wide { u16::from_ne_bytes([s[0],s[1]]) } else { u16::from(s[0]) };
        let run = usize::from(u16::from_le_bytes([s[width],s[width+1]]));
        let Some(end) = written.checked_add(run) else { return false; };
        if run == 0 || end > dest.len() { return false; }
        dest[written..end].fill(value);
        written = end;
    }
    written == dest.len()
}
/// # Safety
/// src and dest are valid disjoint buffers; dest contains count initialized
/// u16 slots. A rejected decode may change scratch bytes but is never published.
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_decode_blocks(
    src: *const u8, len: usize, rle: u8, wide: u8, dest: *mut u16, count: usize,
) -> bool {
    if rle > 1 || wide > 1 || count == 0 || count > MAX_VOXELS ||
        dest.is_null() || (dest as usize) % align_of::<u16>() != 0 { return false; }
    let Some(end_src) = (src as usize).checked_add(len) else { return false; };
    let Some(end_dest) = (dest as usize).checked_add(count * size_of::<u16>()) else { return false; };
    if len != 0 && (src as usize) < end_dest && (dest as usize) < end_src { return false; }
    let Some(src) = (unsafe { read_slice(src,len) }) else { return false; };
    let dest = unsafe { slice::from_raw_parts_mut(dest,count) };
    decode_blocks(src,rle != 0,wide != 0,dest)
}

const fn crc_tables() -> [[u32;256];8] {
    let mut table = [[0u32;256];8];
    let mut i = 0;
    while i < 256 {
        let mut crc = i as u32;
        let mut bit = 0;
        while bit < 8 {
            crc = (crc >> 1) ^ if crc & 1 != 0 { 0xedb88320 } else { 0 };
            bit += 1;
        }
        table[0][i] = crc;
        i += 1;
    }
    let mut row = 1;
    while row < 8 {
        i = 0;
        while i < 256 {
            let prev = table[row-1][i];
            table[row][i] = (prev >> 8) ^ table[0][(prev & 255) as usize];
            i += 1;
        }
        row += 1;
    }
    table
}

static CRC_TABLE: [[u32;256];8] = crc_tables();
// CRC-32/ISO-HDLC; process 8 bytes at once, including unaligned payloads.
fn crc32(src: &[u8], previous: u32) -> u32 {
    let mut c = !previous;
    let groups = src.chunks_exact(8);
    let tail = groups.remainder();
    for s in groups {
        let lo = u32::from_le_bytes([s[0],s[1],s[2],s[3]]) ^ c;
        c = CRC_TABLE[7][(lo & 255) as usize] ^ CRC_TABLE[6][((lo >> 8) & 255) as usize]
          ^ CRC_TABLE[5][((lo >> 16) & 255) as usize] ^ CRC_TABLE[4][(lo >> 24) as usize]
          ^ CRC_TABLE[3][s[4] as usize] ^ CRC_TABLE[2][s[5] as usize]
          ^ CRC_TABLE[1][s[6] as usize] ^ CRC_TABLE[0][s[7] as usize];
    }
    for &b in tail { c = (c >> 8) ^ CRC_TABLE[0][((c ^ u32::from(b)) & 255) as usize]; }
    !c
}
/// # Safety
/// src is readable for len bytes; out is a live aligned u32, not concurrent.
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_crc32(src: *const u8,len: usize,previous:u32,out:*mut u32) -> bool {
    if out.is_null() || (out as usize) % align_of::<u32>() != 0 { return false; }
    let Some(src) = (unsafe { read_slice(src,len) }) else { return false; };
    let crc=crc32(src,previous);
    // No source accesses after the write, including on overlapping output.
    unsafe { out.write(crc); }
    true
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test] fn crc_vectors() {
        assert_eq!(crc32(b"123456789",0),0xcbf43926);
        assert_eq!(crc32(b"56789",crc32(b"1234",0)),0xcbf43926);
        assert_eq!(crc32(&[],123456),123456);
    }
    #[test] fn codec_boundaries() {
        let mut buf=vec![];
        for n in [1,2,3,4,32768,65535,65536,70000] {
            let flat=vec![691u16;n];
            let status=encode_flat(&mut buf,&flat);
            if n<=2 { assert_eq!(status,RAW); continue; }
            assert_eq!(status,RLE);
            let mut decoded=vec![0;n];
            assert!(decode_blocks(&buf,true,true,&mut decoded));
            assert_eq!(decoded,flat);
            assert_eq!(encode_packed(&mut buf,0,&[691],&[],n),RLE);
        }
        let mut out=[0u16;2];
        assert!(!decode_blocks(&[1,0,0],true,false,&mut out));
        assert!(!decode_blocks(&[1,3,0],true,false,&mut out));
        assert!(!decode_blocks(&[1,1,0],true,false,&mut out));
        assert!(decode_blocks(&[1,2,0],true,false,&mut out));
        assert_eq!(out,[1,1]);
        assert_eq!(encode_packed(&mut buf,1,&[1],&[u64::MAX],8),INVALID);
    }
}

// OPCR format 2/5/6/7/8 common block + metadata container.
// Recovery marker and optional light tails retain their original bytes.
const RECOVERY_MARKER:[u8;16]=[b'O',b'P',b'C',b'R',b'-',b'G',b'P',b'U',b'-',b'R',b'E',b'C',1,0xa7,0x5c,0xd2];
const META_INDEX_MASK:u32=0x000f_ffff;
const MAX_CONTAINER:usize=8*1024*1024;
thread_local! {
    // Separate from RLE scratch: wrapping may borrow the RLE result.
    static CONTAINER_SCRATCH: RefCell<Vec<u8>> = const { RefCell::new(Vec::new()) };
}
#[repr(C)]
#[derive(Clone,Copy,Debug,Default,PartialEq,Eq)]
pub struct MetaLayout {
    pub blocks_len:usize,
    pub meta_offset:usize,
    pub end:usize,
    pub meta_count:u32,
    pub encoding:u8,
    pub ordered:u8,
}
fn parse_meta(input:&[u8],count:usize,recovery:bool)->Option<MetaLayout>{
    if count==0||count>MAX_VOXELS||input.len()<5||input[0]>1{return None;}
    let blocks_len=u32::from_ne_bytes(input[1..5].try_into().ok()?) as usize;
    let n_at=5usize.checked_add(blocks_len)?;
    let meta_offset=n_at.checked_add(4)?;
    let meta_count=u32::from_ne_bytes(input.get(n_at..meta_offset)?.try_into().ok()?);
    let end=meta_offset.checked_add((meta_count as usize).checked_mul(3)?)?;
    let metadata=input.get(meta_offset..end)?;
    if recovery&&(meta_count as usize>count||input.get(end..)?!=RECOVERY_MARKER){return None;}
    let mut ordered=true;
    let mut previous=0u16;
    for row in metadata.chunks_exact(3){
        let index=u16::from_ne_bytes([row[0],row[1]]);
        if recovery&&index as usize>=count{return None;}
        ordered&=index>=previous;previous=index;
    }
    Some(MetaLayout{blocks_len,meta_offset,end,meta_count,encoding:input[0],ordered:u8::from(ordered)})
}
/// # Safety
/// input and out are readable/writable for their lengths and do not overlap.
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_parse_meta(input:*const u8,len:usize,count:usize,recovery:u8,out:*mut MetaLayout)->bool{
    if recovery>1||out.is_null()||(out as usize)%align_of::<MetaLayout>()!=0{return false;}
    let Some(input)=(unsafe{read_slice(input,len)}) else{return false;};
    let Some(layout)=parse_meta(input,count,recovery!=0) else{return false;};
    unsafe{out.write(layout);}true
}

const FLAG_RECOVERY:u32=1;
const FLAG_SKY:u32=2;
const FLAG_BLOCK_LIGHT:u32=4;
const FLAG_FINAL_SKY:u32=8;
// Caller owns the source data/flags. Rust builds exactly the previous wire
// layout, preserving native-endian words used by the original OPCR writer.
fn wrap_meta(out:&mut Vec<u8>,encoding:u8,blocks:&[u8],entries:&[u32],
             sky:&[u8],block_light:&[u8],final_sky:&[u8],flags:u32)->u32{
    out.clear();
    if encoding>1||blocks.is_empty()||flags&!15!=0||
        (flags&FLAG_RECOVERY!=0&&flags&!FLAG_RECOVERY!=0)||
        (flags&FLAG_SKY==0&&!sky.is_empty())||
        (flags&FLAG_BLOCK_LIGHT==0&&!block_light.is_empty())||
        (flags&FLAG_FINAL_SKY==0&&!final_sky.is_empty()){return INVALID;}
    let n=entries.iter().filter(|&&word|word>>24!=0).count();
    if n>u32::MAX as usize||blocks.len()>u32::MAX as usize||
       sky.len()>u32::MAX as usize||block_light.len()>u32::MAX as usize{return INVALID;}
    let extra=(if flags&FLAG_RECOVERY!=0{16}else{0})+
              (if flags&(FLAG_BLOCK_LIGHT|FLAG_FINAL_SKY)!=0{4}else{0})+
              (if flags&FLAG_FINAL_SKY!=0{4}else{0});
    let sizes=[9,blocks.len(),n.saturating_mul(3),extra,sky.len(),block_light.len(),final_sky.len()];
    let Some(len)=sizes.iter().try_fold(0usize,|sum,&s|sum.checked_add(s))else{return INVALID;};
    if len>MAX_CONTAINER||out.try_reserve(len).is_err(){return INVALID;}
    out.push(encoding);
    out.extend_from_slice(&(blocks.len() as u32).to_ne_bytes());
    out.extend_from_slice(blocks);
    out.extend_from_slice(&(n as u32).to_ne_bytes());
    for &word in entries {
        let val=(word>>24) as u8;
        if val==0{continue;}
        let index=word&META_INDEX_MASK;
        if index>u16::MAX as u32{out.clear();return INVALID;}
        out.extend_from_slice(&(index as u16).to_ne_bytes());out.push(val);
    }
    if flags&FLAG_RECOVERY!=0{out.extend_from_slice(&RECOVERY_MARKER);}
    if flags&(FLAG_BLOCK_LIGHT|FLAG_FINAL_SKY)!=0{out.extend_from_slice(&(sky.len() as u32).to_ne_bytes());}
    if flags&FLAG_FINAL_SKY!=0{out.extend_from_slice(&(block_light.len() as u32).to_ne_bytes());}
    out.extend_from_slice(sky);out.extend_from_slice(block_light);out.extend_from_slice(final_sky);
    RLE // status 0: an encoded container, not a choice of inner encoding
}
/// # Safety
/// All input slices are readable, with correctly aligned metadata words. No
/// input references CONTAINER_SCRATCH (the independent RLE scratch is allowed).
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_wrap_meta(
    encoding:u8,blocks:*const u8,blocks_len:usize,entries:*const u32,entries_len:usize,
    sky:*const u8,sky_len:usize,block_light:*const u8,block_light_len:usize,
    final_sky:*const u8,final_sky_len:usize,flags:u32,
)->Encoded{
    let Some(blocks)=(unsafe{read_slice(blocks,blocks_len)})else{return Encoded::empty(INVALID);};
    let Some(entries)=(unsafe{read_slice(entries,entries_len)})else{return Encoded::empty(INVALID);};
    let Some(sky)=(unsafe{read_slice(sky,sky_len)})else{return Encoded::empty(INVALID);};
    let Some(block_light)=(unsafe{read_slice(block_light,block_light_len)})else{return Encoded::empty(INVALID);};
    let Some(final_sky)=(unsafe{read_slice(final_sky,final_sky_len)})else{return Encoded::empty(INVALID);};
    CONTAINER_SCRATCH.try_with(|cell|{
        let Ok(mut out)=cell.try_borrow_mut()else{return Encoded::empty(INVALID);};
        let status=wrap_meta(&mut out,encoding,blocks,entries,sky,block_light,final_sky,flags);
        if status!=RLE{out.clear();return Encoded::empty(status);}
        Encoded{data:out.as_ptr(),len:out.len(),status}
    }).unwrap_or_else(|_|Encoded::empty(INVALID))
}

#[cfg(test)]
mod metadata_tests {
    use super::*;
    #[test] fn common_container_layout() {
        let mut out=Vec::new();
        let entries=[(9<<24)|2,8,(17<<24)|7];
        assert_eq!(wrap_meta(&mut out,1,&[1,0,8,0],&entries,&[],&[],&[],FLAG_RECOVERY),0);
        let layout=parse_meta(&out,8,true).unwrap();
        assert_eq!(layout,MetaLayout{blocks_len:4,meta_offset:13,end:19,meta_count:2,encoding:1,ordered:1});
        assert_eq!(&out[layout.end..],RECOVERY_MARKER);
        assert_eq!(&out[13..19],&[2,0,9,7,0,17]);
        assert!(parse_meta(&out[..out.len()-1],8,true).is_none());
        assert!(parse_meta(&out,7,true).is_none());
        assert_eq!(wrap_meta(&mut out,0,&[4,0],&[(2<<24)|5,(1<<24)|2],&[8,9],&[10],&[11,12],FLAG_SKY|FLAG_BLOCK_LIGHT|FLAG_FINAL_SKY),0);
        let layout=parse_meta(&out,8,false).unwrap();
        assert_eq!(layout.ordered,0);
        assert_eq!(&out[layout.end..],&[2,0,0,0,1,0,0,0,8,9,10,11,12]);
        assert!(parse_meta(&out,8,true).is_none());
    }
}

mod index;

mod allocator;

mod file;
