#pragma once
#include "files.hpp"
#include <elf.h>
#include <map>
#include <sys/stat.h>
#include <sys/sysmacros.h>

namespace edge {
using Symbols=std::map<string,uint64_t>;

// Resolve file offsets, independent of ASLR. Only inspect ELF64 executable
// segments and cap allocations, including the string tables.
inline void offsets(const string& path,Symbols& result) {
    std::ifstream in(path,std::ios::binary);
    in.seekg(0,std::ios::end);
    const auto size=in.tellg();
    if (size<=0 || size>512*1024*1024) throw std::runtime_error("unsupported image size");
    auto read=[&](uint64_t pos,void *dst,size_t bytes){
        if (pos>uint64_t(size) || bytes>uint64_t(size)-pos ||
            !in.seekg(pos).read(static_cast<char*>(dst),bytes))
            throw std::runtime_error("truncated ELF");
    };
    Elf64_Ehdr h{};
    read(0,&h,sizeof h);
    if (string_view(reinterpret_cast<char*>(h.e_ident),4)!=ELFMAG ||
        h.e_ident[EI_CLASS]!=ELFCLASS64 || h.e_ident[EI_DATA]!=ELFDATA2LSB ||
        h.e_phentsize!=sizeof(Elf64_Phdr) || h.e_shentsize!=sizeof(Elf64_Shdr))
        throw std::runtime_error("need little-endian ELF64");
    std::vector<Elf64_Phdr> ph(h.e_phnum);
    std::vector<Elf64_Shdr> sh(h.e_shnum);
    read(h.e_phoff,ph.data(),ph.size()*sizeof(Elf64_Phdr));
    read(h.e_shoff,sh.data(),sh.size()*sizeof(Elf64_Shdr));
    for (const auto& s:sh) {
        if ((s.sh_type!=SHT_SYMTAB && s.sh_type!=SHT_DYNSYM) ||
            s.sh_link>=sh.size() || s.sh_entsize!=sizeof(Elf64_Sym)) continue;
        auto names=sh[s.sh_link];
        if (s.sh_size>32*1024*1024 || names.sh_size>32*1024*1024) continue;
        string table(names.sh_size+1,0);
        read(names.sh_offset,table.data(),names.sh_size);
        std::vector<Elf64_Sym> syms(s.sh_size/sizeof(Elf64_Sym));
        read(s.sh_offset,syms.data(),syms.size()*sizeof(Elf64_Sym));
        for (const auto& f:syms) {
            if (!f.st_shndx || f.st_name>=names.sh_size || ELF64_ST_TYPE(f.st_info)!=STT_FUNC) continue;
            auto i=result.find(table.c_str()+f.st_name);
            if (i==result.end()) continue;
            for (const auto& p:ph) {
                auto delta=f.st_value-p.p_vaddr;
                if (p.p_type==PT_LOAD && (p.p_flags&PF_X) && delta<p.p_filesz &&
                    p.p_offset<uint64_t(size) && delta<uint64_t(size)-p.p_offset)
                    i->second=p.p_offset+delta;
            }
        }
    }
}

inline string library(const string& proc) {
    std::ifstream maps(proc+"/maps");
    string line;
    while (std::getline(maps,line)) {
        std::istringstream row(line);
        string addr,mode,offset,file;
        unsigned major_id,minor_id;
        char sep;
        uint64_t inode;
        if (!(row>>addr>>mode>>offset>>std::hex>>major_id>>sep>>minor_id>>std::dec>>inode>>file)
            || mode.find('x')==string::npos || file[0]!='/' ||
            file.substr(file.rfind('/')+1)!="librknnrt.so" ||
            file.find_first_not_of("/.-_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=string::npos) continue;
        struct stat st{};
        if (!stat((proc+"/root"+file).c_str(),&st) && st.st_ino==inode &&
            st.st_dev==makedev(major_id,minor_id)) return proc+"/root"+file;
    }
    return proc+"/exe"; // static test target
}
} // namespace edge
