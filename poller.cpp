#include "poller.h"

poller::poller() : _evs{}
{
    _epfd = epoll_create(1);
    if (_epfd < 0)
    {
        LOG_ERROR("epoll create failed");
        abort();
    }
}

poller::~poller()
{
    close(_epfd);
}

void poller::UpdateEvent(Channel* channel)
{
    const bool ret = HasChannel(channel);
    if (ret == false)
    {
        _channels.insert(std::make_pair(channel->Fd(), channel));
        Epoll_ctl(channel,EPOLL_CTL_ADD);
    }
    Epoll_ctl(channel,EPOLL_CTL_MOD);
}

void poller::RemoveEvent(const Channel* channel)
{
    const auto it = _channels.find(channel->Fd());
    if (it != _channels.end())
    {
        _channels.erase(it);
        Epoll_ctl(channel,EPOLL_CTL_DEL);
    }
}

void poller::Poll(std::vector<Channel*>* active)
{
    int nfds = epoll_wait(_epfd, _evs, MAX_EPOLLEVENTS, -1);
    if (nfds < 0)
    {
        if (errno == EINTR)
        {
            return;
        }
        LOG_ERROR("epoll wait error");
        abort();
    }

    for (int i = 0; i < nfds; i++)
    {
        auto it = _channels.find(_evs[i].data.fd);
        assert(it!=_channels.end());
        uint32_t r_ev = _evs[i].events;
        it->second->SetREvents(r_ev);
        active->push_back(it->second);
    }
}

bool poller::HasChannel(const Channel* channel)
{
    const auto it = _channels.find(channel->Fd());
    if (it == _channels.end())
    {
        return false;
    }
    return true;
}

void poller::Epoll_ctl(const Channel* channel, const int op) const
{
    const int fd = channel->Fd();
    epoll_event ev{};
    ev.events = channel->Events();
    ev.data.fd = fd;
    const int ret = epoll_ctl(_epfd, op, channel->Fd(), &ev);
    if (ret < 0)
    {
        LOG_ERROR("epoll_ctl failed");
    }
}
