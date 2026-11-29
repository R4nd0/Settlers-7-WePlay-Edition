#pragma once
#include <cstdint>
#include <cstring>
#include <iterator>
#include <list>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace On12NativeMailbox {
// Exact byte equality, not a hash alone, establishes reuse. IDs never recycle;
// eviction therefore causes a cold history entry rather than an alias.
class InstanceContents {
public:
    explicit InstanceContents(size_t entries=8192,size_t bytes=16*1024*1024,std::uint64_t hash_mask=UINT64_MAX)
        :max_entries_(entries),max_bytes_(bytes),hash_mask_(hash_mask){}
    std::uint64_t Intern(const std::vector<unsigned char>& data,bool* reused=nullptr){
        if(reused)*reused=false;
        if(data.empty()||!max_entries_||data.size()>max_bytes_)return 0;
        std::uint64_t hash=14695981039346656037ull;size_t at=0;
        for(;data.size()-at>=8;at+=8){std::uint64_t word;std::memcpy(&word,data.data()+at,8);hash=(hash^word)*1099511628211ull;}
        for(;at<data.size();++at)hash=(hash^data[at])*1099511628211ull;hash=(hash^data.size())&hash_mask_;
        std::lock_guard<std::mutex> lock(mutex_);const auto range=index_.equal_range(hash);
        for(auto found=range.first;found!=range.second;++found){auto item=found->second;
            if(item->data==data){if(reused)*reused=true;const auto id=item->id;lru_.splice(lru_.begin(),lru_,item);return id;}}
        if(sequence_==UINT64_MAX)return 0;
        while(!lru_.empty()&&(lru_.size()>=max_entries_||bytes_>max_bytes_-data.size())){
            auto item=std::prev(lru_.end());const auto candidates=index_.equal_range(item->hash);
            for(auto found=candidates.first;found!=candidates.second;++found)if(found->second==item){index_.erase(found);break;}
            bytes_-=item->data.size();lru_.erase(item);
        }
        lru_.push_front({hash,++sequence_,data});
        try{index_.emplace(hash,lru_.begin());}catch(...){lru_.pop_front();throw;}
        bytes_+=data.size();return sequence_;
    }
private:
    struct Entry {std::uint64_t hash,id;std::vector<unsigned char> data;};
    std::mutex mutex_;std::list<Entry> lru_;
    std::unordered_multimap<std::uint64_t,std::list<Entry>::iterator> index_;
    size_t max_entries_,max_bytes_,bytes_=0;std::uint64_t hash_mask_,sequence_=0;
};
}
