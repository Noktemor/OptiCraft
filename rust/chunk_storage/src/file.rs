// An opaque per-region file owned by Rust; C++ controls the transaction ticket
// and durability barrier. IO is positional: one Rust call per read or write.
use std::{fs::{File,OpenOptions},path::PathBuf,slice};
use super::read_slice;
#[cfg(unix)] use std::os::unix::{ffi::OsStrExt,fs::FileExt};
#[cfg(not(unix))] use std::io::{Read,Seek,SeekFrom,Write};

fn path(bytes:&[u8])->Option<PathBuf>{
    if bytes.is_empty()||bytes.contains(&0){return None;}
    #[cfg(unix)] { Some(PathBuf::from(std::ffi::OsStr::from_bytes(bytes))) }
    #[cfg(not(unix))] { Some(PathBuf::from(std::str::from_utf8(bytes).ok()?)) }
}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_open_file(p:*const u8,n:usize)->*mut File{
    let Some(bytes)=(unsafe{read_slice(p,n)})else{return std::ptr::null_mut();};
    let Some(path)=path(bytes)else{return std::ptr::null_mut();};
    match OpenOptions::new().read(true).write(true).open(path){
        Ok(file)=>Box::into_raw(Box::new(file)),Err(_)=>std::ptr::null_mut()
    }
}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_close_file(file:*mut File){
    if !file.is_null(){drop(unsafe{Box::from_raw(file)});}
}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_read_at(file:*mut File,offset:u64,p:*mut u8,n:usize)->bool{
    if file.is_null()||n>isize::MAX as usize||offset.checked_add(n as u64).is_none(){return false;}
    if n==0{return true;}
    if p.is_null(){return false;}
    let out=unsafe{slice::from_raw_parts_mut(p,n)};
    let f=unsafe{&mut *file};
    #[cfg(unix)] { f.read_exact_at(out,offset).is_ok() }
    #[cfg(not(unix))] { f.seek(SeekFrom::Start(offset)).and_then(|_|f.read_exact(out)).is_ok() }
}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_write_at(file:*mut File,offset:u64,p:*const u8,n:usize)->bool{
    if file.is_null()||offset.checked_add(n as u64).is_none(){return false;}
    let Some(bytes)=(unsafe{read_slice(p,n)})else{return false;};
    let f=unsafe{&mut *file};
    #[cfg(unix)] { f.write_all_at(bytes,offset).is_ok() }
    #[cfg(not(unix))] { f.seek(SeekFrom::Start(offset)).and_then(|_|f.write_all(bytes)).is_ok() }
}
// Retry interruptions without converting an ordinary I/O failure into success.
fn sync_retry(f:&File)->bool{
    loop{
        match f.sync_all(){
            Ok(())=>return true,
            Err(e) if e.kind()==std::io::ErrorKind::Interrupted=>continue,
            Err(_)=>return false,
        }
    }
}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_sync_file(file:*mut File)->bool{
    if file.is_null(){return false;}
    sync_retry(unsafe{&*file})
}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_create_file(p:*const u8,n:usize)->bool{
    let Some(bytes)=(unsafe{read_slice(p,n)})else{return false;};
    let Some(path)=path(bytes)else{return false;};
    // Preserve an existing path if create races with another owner.
    OpenOptions::new().read(true).write(true).create(true).truncate(false).open(path).is_ok()
}
#[no_mangle]
pub unsafe extern "C" fn oc_chunk_storage_sync_parent(p:*const u8,n:usize)->bool{
    let Some(bytes)=(unsafe{read_slice(p,n)})else{return false;};
    let Some(path)=path(bytes)else{return false;};
    #[cfg(unix)] {
        let parent=path.parent().filter(|p|!p.as_os_str().is_empty()).unwrap_or(std::path::Path::new("."));
        let Ok(dir)=File::open(parent)else{return false;};
        if !dir.metadata().map(|m|m.is_dir()).unwrap_or(false){return false;}
        sync_retry(&dir)
    }
    #[cfg(not(unix))] { let _=path; true }
}
#[cfg(test)]
mod tests{
    use super::*;
    #[test] fn positional_file_lifecycle(){
        let path=std::env::temp_dir().join(format!("oc-rust-storage-io-{}",std::process::id()));
        let _=std::fs::remove_file(&path);
        let bytes=path.to_str().unwrap().as_bytes();
        assert!(unsafe{oc_chunk_storage_open_file(bytes.as_ptr(),bytes.len())}.is_null());
        assert!(unsafe{oc_chunk_storage_create_file(bytes.as_ptr(),bytes.len())});
        let f=unsafe{oc_chunk_storage_open_file(bytes.as_ptr(),bytes.len())};
        assert!(!f.is_null());
        assert!(unsafe{oc_chunk_storage_write_at(f,4096,b"OPCR".as_ptr(),4)});
        assert!(unsafe{oc_chunk_storage_write_at(f,0,b"data".as_ptr(),4)});
        let mut out=[0;4];
        assert!(unsafe{oc_chunk_storage_read_at(f,4096,out.as_mut_ptr(),4)});assert_eq!(&out,b"OPCR");
        assert!(unsafe{oc_chunk_storage_read_at(f,0,out.as_mut_ptr(),4)});assert_eq!(&out,b"data");
        assert!(!unsafe{oc_chunk_storage_read_at(f,4098,out.as_mut_ptr(),4)});
        assert!(!unsafe{oc_chunk_storage_write_at(f,u64::MAX,b"OPCR".as_ptr(),4)});
        assert!(unsafe{oc_chunk_storage_sync_file(f)});
        unsafe{oc_chunk_storage_close_file(f);}
        assert!(unsafe{oc_chunk_storage_create_file(bytes.as_ptr(),bytes.len())});
        assert!(unsafe{oc_chunk_storage_sync_parent(bytes.as_ptr(),bytes.len())});
        assert_eq!(std::fs::metadata(&path).unwrap().len(),4100);
        std::fs::remove_file(path).unwrap();
    }
}
