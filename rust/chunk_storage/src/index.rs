// OPCR commit headers and paged directory wire records. Native-endian is the
// historical OPCR convention, including the CRC-covered prefix.
use super::{crc32,read_slice};
use std::{mem::{align_of,size_of},slice};

const HEADER_SIZE:usize=64;
const CURRENT_VERSION:u32=5;
const DIRECTORY_STRIDE:usize=24;
const PAGE_LIMIT:u32=512;
#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Header {
    pub index_offset:u64,
    pub generation:u64,
    pub index_count:u32,
    pub index_crc:u32,
    pub version:u32,
}
fn word32(bytes:&[u8],i:usize)->u32{u32::from_ne_bytes(bytes[i..i+4].try_into().unwrap())}
fn word64(bytes:&[u8],i:usize)->u64{u64::from_ne_bytes(bytes[i..i+8].try_into().unwrap())}
fn put32(bytes:&mut[u8],i:usize,v:u32){bytes[i..i+4].copy_from_slice(&v.to_ne_bytes());}
fn put64(bytes:&mut[u8],i:usize,v:u64){bytes[i..i+8].copy_from_slice(&v.to_ne_bytes());}
fn parse_header(bytes:&[u8],slot:u32,sector:u32,side:u32,height:u32)->Option<Header>{
    if bytes.len()!=HEADER_SIZE||&bytes[..4]!=b"OPCR"||slot>1{return None;}
    let version=word32(bytes,4);
    if !(1..=CURRENT_VERSION).contains(&version)||(version==1&&slot!=0)||
        word32(bytes,8)!=sector||word32(bytes,24)!=side||word32(bytes,28)!=height||
        word32(bytes,32)!=side{return None;}
    let generation=if version>=2{
        let g=word64(bytes,36);
        if g==0||crc32(&bytes[..48],0)!=word32(bytes,48){return None;}
        g
    }else{0};
    Some(Header{index_offset:word64(bytes,12),generation,index_count:word32(bytes,20),index_crc:word32(bytes,44),version})
}
fn write_header(header:&Header,sector:u32,side:u32,height:u32)->Option<[u8;HEADER_SIZE]>{
    if header.version!=CURRENT_VERSION||header.generation==0{return None;}
    let mut bytes=[0u8;HEADER_SIZE];
    bytes[..4].copy_from_slice(b"OPCR");
    put32(&mut bytes,4,header.version);put32(&mut bytes,8,sector);
    put64(&mut bytes,12,header.index_offset);put32(&mut bytes,20,header.index_count);
    put32(&mut bytes,24,side);put32(&mut bytes,28,height);put32(&mut bytes,32,side);
    put64(&mut bytes,36,header.generation);put32(&mut bytes,44,header.index_crc);
    let crc=crc32(&bytes[..48],0);put32(&mut bytes,48,crc);
    Some(bytes)
}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_parse_header(p:*const u8,n:usize,slot:u32,sector:u32,side:u32,height:u32,out:*mut Header)->bool{
    if out.is_null()||(out as usize)%align_of::<Header>()!=0{return false;}
    let Some(bytes)=(unsafe{read_slice(p,n)})else{return false;};
    let Some(header)=parse_header(bytes,slot,sector,side,height)else{return false;};
    unsafe{out.write(header);}true
}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_write_header(h:*const Header,sector:u32,side:u32,height:u32,p:*mut u8,n:usize)->bool{
    if h.is_null()||(h as usize)%align_of::<Header>()!=0||p.is_null()||n!=HEADER_SIZE{return false;}
    let header=unsafe{h.read()};
    let Some(bytes)=write_header(&header,sector,side,height)else{return false;};
    unsafe{std::ptr::copy_nonoverlapping(bytes.as_ptr(),p,HEADER_SIZE);}true
}
#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct TableRange{pub bytes:u64,pub first:u32,pub count:u32}
fn table_range(offset:u64,count:u32,stride:u32,sector:u32,file_size:u64,max_bytes:u64)->Option<TableRange>{
    if count==0{return Some(TableRange::default());}
    if sector==0||stride==0{return None;}
    let sec=u64::from(sector);
    let bytes=u64::from(count)*u64::from(stride);
    if offset<sec||offset%sec!=0||offset>file_size||bytes>file_size-offset||bytes>max_bytes{return None;}
    let first=u32::try_from(offset/sec).ok()?;
    let end=u32::try_from(offset.checked_add(bytes)?.checked_add(sec-1)?/sec).ok()?;
    Some(TableRange{bytes,first,count:end.checked_sub(first)?})
}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_table_range(offset:u64,count:u32,stride:u32,sector:u32,file_size:u64,max_bytes:u64,out:*mut TableRange)->bool{
    if out.is_null()||(out as usize)%align_of::<TableRange>()!=0{return false;}
    let Some(range)=table_range(offset,count,stride,sector,file_size,max_bytes)else{return false;};
    unsafe{out.write(range);}true
}
#[repr(C)]
#[derive(Clone,Copy,Debug,Default,PartialEq,Eq)]
pub struct DirectoryRow{pub x:i32,pub y:i32,pub z:i32,pub first:u32,pub count:u32,pub crc:u32}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_parse_directory(p:*const u8,n:usize,out:*mut DirectoryRow,count:usize)->bool{
    if count.checked_mul(DIRECTORY_STRIDE)!=Some(n)||count>isize::MAX as usize/size_of::<DirectoryRow>(){return false;}
    let Some(bytes)=(unsafe{read_slice(p,n)})else{return false;};
    if count==0{return true;}
    if out.is_null()||(out as usize)%align_of::<DirectoryRow>()!=0{return false;}
    // Output belongs to the caller; all fields are integer values, and the
    // caller discards the whole temporary table if any page is invalid.
    for (i,b) in bytes.chunks_exact(DIRECTORY_STRIDE).enumerate(){
        let count=word32(b,16);
        if count==0||count>PAGE_LIMIT{return false;}
        let row=DirectoryRow{x:word32(b,0) as i32,y:word32(b,4) as i32,z:word32(b,8) as i32,
            first:word32(b,12),count,crc:word32(b,20)};
        unsafe{out.add(i).write(row);}
    }
    true
}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_write_directory(rows:*const DirectoryRow,count:usize,p:*mut u8,n:usize)->bool{
    if count.checked_mul(DIRECTORY_STRIDE)!=Some(n)||n>isize::MAX as usize{return false;}
    let Some(rows)=(unsafe{read_slice(rows,count)})else{return false;};
    if count==0{return true;}
    if p.is_null()||rows.iter().any(|r|r.count==0||r.count>PAGE_LIMIT){return false;}
    let bytes=unsafe{slice::from_raw_parts_mut(p,n)};
    for (r,b) in rows.iter().zip(bytes.chunks_exact_mut(DIRECTORY_STRIDE)){
        put32(b,0,r.x as u32);put32(b,4,r.y as u32);put32(b,8,r.z as u32);
        put32(b,12,r.first);put32(b,16,r.count);put32(b,20,r.crc);
    }
    true
}
#[cfg(test)]
mod tests{
    use super::*;
    #[test] fn commit_header(){
        let h=Header{version:5,index_offset:4096,generation:7,index_count:13,index_crc:99};
        let mut bytes=write_header(&h,4096,32,32).unwrap();
        assert_eq!(parse_header(&bytes,1,4096,32,32),Some(h));
        bytes[28]^=1;assert!(parse_header(&bytes,1,4096,32,32).is_none());
        bytes[28]^=1;bytes[48]^=1;assert!(parse_header(&bytes,1,4096,32,32).is_none());
        put32(&mut bytes,4,1);assert!(parse_header(&bytes,1,4096,32,32).is_none());
        assert_eq!(parse_header(&bytes,0,4096,32,32).unwrap().generation,0);
    }
    #[test] fn ranges(){
        assert_eq!(table_range(4096,512,56,4096,65536,u64::MAX),Some(TableRange{bytes:28672,first:1,count:7}));
        assert!(table_range(4097,1,24,4096,8192,u64::MAX).is_none());
        assert!(table_range(u64::MAX-4095,1,56,4096,u64::MAX,u64::MAX).is_none());
        assert!(table_range(4096,512,56,4096,8192,u64::MAX).is_none());
        assert!(table_range(4096,512,56,4096,65536,28671).is_none());
    }
}

const LEGACY_ENTRY_STRIDE:usize=32;
const CURRENT_ENTRY_STRIDE:usize=56;
const CHECKSUM_FLAG:u32=0x8000_0000;
const PROCEDURAL_FLAG:u32=0x4000_0000;
#[repr(C)]
#[derive(Clone,Copy,Debug,Default,PartialEq,Eq)]
pub struct EntryRow{
    pub x:i32,pub y:i32,pub z:i32,
    pub first:u32,pub sectors:u32,pub payload:u32,pub format:u32,pub checksum:u32,pub flags:u32,
    pub optical_low:u64,pub optical_high:u64,pub optical_tag:u64,
}
fn parse_entry(b:&[u8],version:u32,sector:u32,file_size:u64,limits:&[u64],group:Option<[i32;3]>)->Option<EntryRow>{
    if version<1||version>CURRENT_VERSION||sector==0||limits.len()!=9||
        b.len()!=if version>=4{CURRENT_ENTRY_STRIDE}else{LEGACY_ENTRY_STRIDE}{return None;}
    let (x,y,z)=(word32(b,0) as i32,word32(b,4) as i32,word32(b,8) as i32);
    if let Some(g)=group{
        if [x.div_euclid(8),y.div_euclid(8),z.div_euclid(8)]!=g{return None;}
    }
    let (first,sectors,payload)=(word32(b,12),word32(b,16),word32(b,20));
    let mut format=word32(b,24);
    let checksummed=version>=2&&format&CHECKSUM_FLAG!=0;
    let procedural=checksummed&&version>=5&&format&PROCEDURAL_FLAG!=0;
    let checksum=if checksummed{
        format&=!(CHECKSUM_FLAG|if version>=5{PROCEDURAL_FLAG}else{0});
        word32(b,28)
    }else{0};
    let (optical_low,optical_high,optical_tag)=if version>=4&&checksummed{
        (word64(b,32),word64(b,40),word64(b,48))
    }else{(0,0,0)};
    let start=u64::from(first)*u64::from(sector);
    if first==0||sectors==0||payload==0||u64::from(payload)>*limits.get(format as usize)?||
        (format>=6&&!checksummed)||first.checked_add(sectors).is_none()||
        u64::from(sectors)!=(u64::from(payload)+u64::from(sector)-1)/u64::from(sector)||
        start>file_size||u64::from(payload)>file_size-start{return None;}
    Some(EntryRow{x,y,z,first,sectors,payload,format,checksum,
        flags:u32::from(checksummed)|u32::from(procedural)*2,optical_low,optical_high,optical_tag})
}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_parse_entries(
    p:*const u8,n:usize,version:u32,sector:u32,file_size:u64,
    limits:*const u64,group:*const i32,out:*mut EntryRow,count:usize)->bool{
    if !(1..=CURRENT_VERSION).contains(&version)||count>PAGE_LIMIT as usize{return false;}
    let stride=if version>=4{CURRENT_ENTRY_STRIDE}else{LEGACY_ENTRY_STRIDE};
    if count.checked_mul(stride)!=Some(n){return false;}
    let Some(bytes)=(unsafe{read_slice(p,n)})else{return false;};
    let Some(limits)=(unsafe{read_slice(limits,9)})else{return false;};
    let group=if group.is_null(){None}else{
        let Some(g)=(unsafe{read_slice(group,3)})else{return false;};
        Some([g[0],g[1],g[2]])
    };
    if count==0{return true;}
    if out.is_null()||(out as usize)%align_of::<EntryRow>()!=0{return false;}
    for (i,b) in bytes.chunks_exact(stride).enumerate(){
        let Some(r)=parse_entry(b,version,sector,file_size,limits,group)else{return false;};
        unsafe{out.add(i).write(r);}
    }
    true
}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_write_entries(
    rows:*const EntryRow,count:usize,p:*mut u8,n:usize)->bool{
    if count>PAGE_LIMIT as usize||count.checked_mul(CURRENT_ENTRY_STRIDE)!=Some(n){return false;}
    let Some(rows)=(unsafe{read_slice(rows,count)})else{return false;};
    if count==0{return true;}
    if p.is_null()||rows.iter().any(|r|r.format>8||r.flags&!3!=0){return false;}
    let bytes=unsafe{slice::from_raw_parts_mut(p,n)};
    for (r,b) in rows.iter().zip(bytes.chunks_exact_mut(CURRENT_ENTRY_STRIDE)){
        put32(b,0,r.x as u32);put32(b,4,r.y as u32);put32(b,8,r.z as u32);
        put32(b,12,r.first);put32(b,16,r.sectors);put32(b,20,r.payload);
        put32(b,24,r.format|if r.flags&1!=0{CHECKSUM_FLAG}else{0}|if r.flags&2!=0{PROCEDURAL_FLAG}else{0});
        put32(b,28,r.checksum);put64(b,32,r.optical_low);put64(b,40,r.optical_high);put64(b,48,r.optical_tag);
    }
    true
}
#[cfg(test)]
mod entry_tests{
    use super::*;
    #[test] fn versioned_flags_and_geometry(){
        let limits=[65536u64;9];
        let r=EntryRow{x:-1,y:-9,z:7,first:1,sectors:1,payload:100,format:5,checksum:12,flags:3,optical_low:10,optical_high:11,optical_tag:9};
        let mut b=[0u8;56];
        assert!(unsafe{oc_chunk_storage_write_entries(&r,1,b.as_mut_ptr(),56)});
        assert_eq!(parse_entry(&b,5,4096,8192,&limits,Some([-1,-2,0])),Some(r));
        assert!(parse_entry(&b,5,4096,4195,&limits,None).is_none());
        assert!(parse_entry(&b,4,4096,8192,&limits,None).is_none()); // v4 has no procedural flag
        assert!(parse_entry(&b,5,4096,8192,&limits,Some([0,-2,0])).is_none());
        put32(&mut b,24,5|CHECKSUM_FLAG);
        let got=parse_entry(&b[..32],3,4096,8192,&limits,None).unwrap();
        assert_eq!(got.flags,1);assert_eq!(got.optical_tag,0);
        assert!(parse_entry(&b[..32],1,4096,8192,&limits,None).is_none());
        put32(&mut b,24,6);assert!(parse_entry(&b,5,4096,8192,&limits,None).is_none());
    }
}
