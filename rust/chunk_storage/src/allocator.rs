// Sector interval primitives. The owner supplies contiguous capacity; Rust
// never reallocates or frees foreign allocations. All sector intervals are
// half-open [first, first+count), with sector 0 reserved for commit headers.
use std::{mem::{align_of,size_of},slice};
#[repr(C)]
#[derive(Clone,Copy,Debug,Default,PartialEq,Eq)]
pub struct Range{pub first:u32,pub count:u32}
unsafe fn ranges<'a>(p:*mut Range,n:usize)->Option<&'a mut[Range]>{
    if n==0{return Some(&mut[]);}
    if p.is_null()||(p as usize)%align_of::<Range>()!=0||n>isize::MAX as usize/size_of::<Range>(){return None;}
    (p as usize).checked_add(n*size_of::<Range>())?;
    Some(unsafe{slice::from_raw_parts_mut(p,n)})
}
fn build_free(used:&mut[Range],out:&mut[Range])->Option<(usize,u32)>{
    if out.len()<used.len(){return None;}
    used.sort_unstable_by_key(|r|(r.first,r.count));
    let mut cursor=1;
    let mut n=0;
    for r in used{
        let end=r.first.checked_add(r.count)?;
        if r.first<cursor||r.count==0{return None;}
        if r.first>cursor{out[n]=Range{first:cursor,count:r.first-cursor};n+=1;}
        cursor=end;
    }
    Some((n,cursor))
}
#[repr(C)]
#[derive(Clone,Copy,Debug,Default,PartialEq,Eq)]
pub struct Built{pub len:usize,pub next:u32}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_build_free(used:*mut Range,n:usize,out:*mut Range,cap:usize,result:*mut Built)->bool{
    if result.is_null()||(result as usize)%align_of::<Built>()!=0{return false;}
    let Some(used)=(unsafe{ranges(used,n)})else{return false;};
    let Some(out)=(unsafe{ranges(out,cap)})else{return false;};
    let Some((len,next))=build_free(used,out)else{return false;};
    unsafe{result.write(Built{len,next});}true
}
#[repr(C)]
#[derive(Clone,Copy,Debug,Default,PartialEq,Eq)]
pub struct Allocation{
    pub len:usize,pub first:u32,pub next:u32,pub gap_first:u32,pub gap_count:u32,
}
fn allocate(free:&mut[Range],count:u32,min_sector:u32,next:u32)->Option<Allocation>{
    if count==0{return None;}
    let len=free.len();
    for i in 0..len{
        if free[i].first<min_sector||free[i].count<count{continue;}
        let first=free[i].first;
        if free[i].count==count{
            free.copy_within(i+1..len,i);
            return Some(Allocation{len:len-1,first,next,gap_first:0,gap_count:0});
        }
        free[i].first=first.checked_add(count)?;
        free[i].count-=count;
        return Some(Allocation{len,first,next,gap_first:0,gap_count:0});
    }
    let first=next.max(min_sector);
    let end=first.checked_add(count)?;
    Some(Allocation{len,first,next:end,gap_first:next,gap_count:first-next})
}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_allocate(free:*mut Range,n:usize,count:u32,min_sector:u32,next:u32,out:*mut Allocation)->bool{
    if out.is_null()||(out as usize)%align_of::<Allocation>()!=0{return false;}
    let Some(free)=(unsafe{ranges(free,n)})else{return false;};
    let Some(r)=allocate(free,count,min_sector,next)else{return false;};
    unsafe{out.write(r);}true
}
fn merge(free:&mut[Range])->Option<usize>{
    if free.iter().any(|r|r.first.checked_add(r.count).is_none()){return None;}
    free.sort_unstable_by_key(|r|r.first);
    let mut used=0usize;
    for i in 0..free.len(){
        let r=free[i];
        if used>0&&free[used-1].first.checked_add(free[used-1].count)?==r.first{
            free[used-1].count=free[used-1].count.checked_add(r.count)?;
        }else{
            free[used]=r;used+=1;
        }
    }
    Some(used)
}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_merge_free(free:*mut Range,n:usize,out:*mut usize)->bool{
    if out.is_null()||(out as usize)%align_of::<usize>()!=0{return false;}
    let Some(free)=(unsafe{ranges(free,n)})else{return false;};
    let Some(len)=merge(free)else{return false;};
    unsafe{out.write(len);}true
}
#[cfg(test)]
mod tests{
    use super::*;
    fn r(first:u32,count:u32)->Range{Range{first,count}}
    #[test] fn free_and_overlap(){
        let mut occupied=[r(12,4),r(2,2),r(8,2)];
        let mut free=[r(0,0);3];
        assert_eq!(build_free(&mut occupied,&mut free),Some((3,16)));
        assert_eq!(free,[r(1,1),r(4,4),r(10,2)]);
        assert!(build_free(&mut [r(2,3),r(4,1)],&mut free).is_none());
        assert!(build_free(&mut [r(u32::MAX,1)],&mut free).is_none());
    }
    #[test] fn allocation_and_snapshot(){
        let mut free=[r(1,1),r(4,4),r(10,2)];
        assert_eq!(allocate(&mut free,3,0,16),Some(Allocation{len:3,first:4,next:16,gap_first:0,gap_count:0}));
        assert_eq!(free[1],r(7,1));
        let a=allocate(&mut free,1,8,16).unwrap();assert_eq!(a.first,10);
        let a=allocate(&mut free,2,25,16).unwrap();assert_eq!((a.first,a.next,a.gap_first,a.gap_count),(25,27,16,9));
        assert!(allocate(&mut free,1,u32::MAX,16).is_none());
        let mut merged=[r(7,2),r(2,2),r(4,3)];
        assert_eq!(merge(&mut merged),Some(1));assert_eq!(merged[0],r(2,7));
    }
}
