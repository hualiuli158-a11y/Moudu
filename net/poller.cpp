#include "poller.h"
#include "channel.h"
#include "logger.h"

#include <cassert>
#include <cerrno>
#include <cstdlib>
#include <stdexcept>
#include <system_error>
#include <unistd.h>

poller::poller() : _evs{}
{
    _epfd = epoll_create1(EPOLL_CLOEXEC);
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
    const auto it = _channels.find(channel->Fd());
    if (it == _channels.end())
    {
        _channels.emplace(channel->Fd(), channel);
        try
        {
            Epoll_ctl(channel, EPOLL_CTL_ADD);
        }
        catch (...)
        {
            _channels.erase(channel->Fd());
            throw;
        }
        return;
    }
    if (it->second != channel) throw std::logic_error("fd belongs to another channel");
    Epoll_ctl(channel, EPOLL_CTL_MOD);
}

void poller::RemoveEvent(const Channel* channel)
{
    const auto it = _channels.find(channel->Fd());
    if (it != _channels.end())
    {
        if (it->second != channel) throw std::logic_error("fd belongs to another channel");
        Epoll_ctl(channel, EPOLL_CTL_DEL);
        _channels.erase(it);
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

void poller::Epoll_ctl(const Channel* channel, const int op) const
{
    const int fd = channel->Fd();
    epoll_event ev{};
    ev.events = channel->Events();
    ev.data.fd = fd;
    const int ret = epoll_ctl(_epfd, op, channel->Fd(), &ev);
    if (ret < 0)
    {
        throw std::system_error(errno, std::generic_category(), "epoll_ctl failed");
    }
}
