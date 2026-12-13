//
// Created by 徐念念 on 2026/10/17.
//

#ifndef MOUDU_POLLER_H
#define MOUDU_POLLER_H

#include <sys/epoll.h>
#include <unordered_map>
#include <vector>

class Channel;

inline constexpr int MAX_EPOLLEVENTS = 1024;

//这个类想表示的意思是把某个已经设置好的Channel（这里的设置好意思是设置里希望监控的事件），同时提供了三个接口
//来对某个fd所代表的Channel进行修改和删除

//同时这个类提供了获取到活跃事件的方法

//如何使用？
//在未来已经有一个Channel管理的是监听fd，然后通过接口将Channel放入这个epoll实例中，这样循环就可以跑起来了
class poller
{
public:
    poller();

    ~poller();

    poller(const poller&) = delete;
    poller& operator=(const poller&) = delete;

    //如果事件不存在，就创建，如果存在，就更改需要监控的事件
    void UpdateEvent(Channel* channel);

    void RemoveEvent(const Channel* channel);

    void Poll(std::vector<Channel*>* active);

private:

    //将channel挂载到epoll实例上面
    void Epoll_ctl(const Channel* channel, const int op) const;

    int _epfd;
    epoll_event _evs[MAX_EPOLLEVENTS];
    std::unordered_map<int, Channel*> _channels;
};

#endif // MOUDU_POLLER_H
