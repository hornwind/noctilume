#include "renderer.h"

namespace {
using flora::Point;
using flora::Random;
constexpr int hz = 15, maxAge = 82*hz;
constexpr float dt = 1.f/hz;
constexpr float low = .75f, high = 2.25f;

float squared(Point v) { return v.x*v.x+v.y*v.y; }

Point limitSpeed(Point v, float speed) {
    const float d2 = squared(v);
    return d2 > speed*speed ? v*(speed/std::sqrt(d2)) : v;
}

float ease(float x) {
    x = std::clamp(x,0.f,1.f);
    return x*x*(3-2*x);
}

float surge(float elapsed, float duration) {
    return ease(elapsed/.73f)*ease((duration-elapsed)/1.15f);
}

int runLength(Random& r, int available) {
    // Leave room for the delayed follower and the fade at the end of a pass.
    if (available >= 25*hz && r.next() < .64f)
        return std::min(available-4*hz,int(hz*r.range(21,29)));
    return int(hz*r.range(7,10));
}

// Each flier measures z from the point on the coast where its pass began.
float relative(float z, float origin) {
    const float d = z-origin;
    return d > 4096 ? d-8192 : d < -4096 ? d+8192 : d;
}
}

Point WispFlight::separation(const Flier& from, const Flier& to) {
    Point delta = to.previous-from.previous;
    delta.y += relative(to.origin,from.origin);
    return delta;
}

int WispFlight::chooseGroup(Flier& f, int count, int available, int chase, int avoid) {
    // A transfer needs company at both ends. After a chase the participants
    // already form a group, and may settle with a pair close to the finish.
    Point offset[WispField::limit];
    int candidates[WispField::limit], n = 0;
    bool together = chase >= 0;
    for (int j = 0; j < count; ++j) {
        const auto& other = fliers[j];
        if (other.age < 4*hz || other.period-other.age < 4*hz || other.age < other.hideUntil) continue;
        if (chase < 0) {
            if (other.traveller) continue;
        } else {
            if (j == chase || other.target >= 0 || other.destination >= 0) continue;
            if (other.leader && other.age >= other.runAt && other.age < other.runAt+other.duration) continue;
            if (avoid >= 0 && std::abs(separation(fliers[avoid],other).y) < 28) continue;
        }
        const Point delta = separation(f,other);
        if (squared(delta) < 14*14) together = true;
        const float distance = chase < 0 ? std::abs(delta.y) : std::sqrt(squared(delta));
        if (chase < 0 ? (distance < 26 || distance > 84) : distance > 58) continue;
        const int time = int(hz*(5+distance/(chase < 0 ? 3.2f : 2.45f)));
        if (std::min(other.period-other.age,available) < time) continue;
        offset[j] = delta;
        candidates[n++] = j;
    }
    if (!together || n < 2) return -1;
    int choices = 0, selected = -1;
    for (int a = 0; a < n; ++a) {
        const int j = candidates[a];
        for (int b = 0; b < n; ++b) {
            if (a == b || squared(offset[j]-offset[candidates[b]]) > 14*14) continue;
            if (f.random.next()*float(++choices) < 1) selected = j;
            break;
        }
    }
    return selected;
}

void WispFlight::visit(Flier& f, int destination) {
    const Point delta = separation(f,fliers[destination]);
    f.destination = destination;
    f.direction = delta.y > 0 ? 1.f : -1.f;
    f.turnAt = f.position.y+delta.y+f.direction*15;
    f.visitEnd = f.age+int(hz*(6+std::sqrt(squared(delta))/2.7f));
}

void WispFlight::finishChase(int leader, int count) {
    auto& first = fliers[leader];
    int party[WispField::limit] = {leader};
    int size = 1, available = first.period-first.age;
    for (int j = 0; j < count; ++j) {
        const auto& f = fliers[j];
        if (f.age < 0 || f.target != leader) continue;
        if (first.age < first.runAt+first.duration+f.delay) return;
        party[size++] = j;
        available = std::min(available,f.period-f.age);
    }
    if (size == 1) return;

    // Decide once while all pursuers are still marked, so neither the
    // quarry nor its own followers can masquerade as a destination.
    const float choice = first.random.next();
    const bool retreat = choice < .06f && available >= 13*hz;
    int group = -1, second = -1;
    if (choice >= .06f && choice < .64f) {
        group = chooseGroup(first,count,available,leader);
        if (group >= 0 && choice < .35f)
            second = chooseGroup(first,count,available,leader,group);
    }
    const float bearing = first.velocity.y >= 0 ? 1.f : -1.f;
    for (int k = 0; k < size; ++k) {
        auto& f = fliers[party[k]];
        auto& r = f.random;
        f.target = -1;
        f.direction = k%2 ? -bearing : bearing;
        f.turnAt = f.position.y+f.direction*r.range(24,46);
        f.setback = k%2 ? r.range(14,19) : r.range(8,12);
        f.speed = r.range(.92f,1.52f);
        f.remaining = int(hz*r.range(6,10));
        f.restUntil = f.age+f.remaining;
        if (group >= 0) {
            visit(f,second >= 0 && k%2 ? second : group);
            f.restUntil = f.visitEnd;
        } else if (retreat) {
            f.setback = r.range(33,40);
            f.speed = r.range(2.55f,3.05f);
            f.remaining = int(hz*r.range(13,17));
            f.hideUntil = f.age+f.remaining;
            f.restUntil = f.hideUntil+5*hz;
        }
    }
}

void WispFlight::move(int count, uint32_t seed, const Vegetation& grove) {
    const float along = float(flightRoute(double(tick)/hz,seed));
    int starts[WispField::limit], runs = 0;
    for (int i = 0; i < count; ++i) {
        auto& f = fliers[i];
        if (++f.age < 0) continue;
        auto& r = f.random;
        if (f.age == f.period) f.age = 0;
        if (f.age == 0) {
            r.state = seed^(uint32_t(tick)*0x9e3779b9u)^(0x85ebca6bu*unsigned(i+1));
            f.origin = along;
            f.position.y = r.range(48,98);
            Coast::plantRoot(along+f.position.y,r.range(9,20),f.position.x,f.height);
            f.height += r.range(1,2);
            f.phase = r.next()*flora::turn;
            f.hue = r.next();
            f.pink = r.next() < .085f;
            f.traveller = (unsigned(i)+seed)%4 == 0;
            f.leader = !f.traveller && r.next() < .56f;
            f.pace = r.range(1.15f,2.1f);
            f.direction = f.position.y < 65 && r.next() < .67f ? 1.f : -1.f;
            f.turnAt = f.position.y+f.direction*r.range(24,49);
            f.velocity = {};
            f.target = -1;
            f.remaining = 0;
            f.runAt = int(hz*r.range(5,14));
            f.duration = runLength(r,f.period-f.runAt);
            f.destination = -1;
            f.visitAt = int(hz*r.range(4,10));
            f.restUntil = f.hideUntil = 0;
            f.cover = 0;
        }
        if (f.leader) {
            if (f.age > f.runAt+f.duration+2*hz && f.age >= f.restUntil) {
                f.runAt = f.age+int(hz*r.range(9,18));
                f.duration = runLength(r,f.period-f.runAt);
            }
            // Snapshot before anyone moves. Followers read the path after
            // trunk avoidance, including the leader's actual changes of pace.
            if (f.age == f.runAt) starts[runs++] = i;
            f.trail[f.age%history] = {f.position,f.velocity,
                f.height-Coast::groundHeight(f.origin+f.position.y,f.position.x)};
        }
        f.previous = f.position;
        f.lastHeight = f.height;
    }

    // Let even the last follower complete its delayed turn before the
    // entire party changes course. Use the same position snapshot for all.
    for (int i = 0; i < count; ++i) {
        const auto& f = fliers[i];
        const int past = f.age-f.runAt-f.duration;
        if (f.leader && past >= 8 && past < history) finishChase(i,count);
    }

    for (int i = 0; i < count; ++i) {
        auto& f = fliers[i];
        if (f.age < 0) continue;
        auto& r = f.random;
        const float ahead = relative(f.origin,along)+f.position.y;
        const bool racing = f.leader && f.age >= f.runAt && f.age < f.runAt+f.duration;
        const bool resting = f.age < f.restUntil;
        const bool hiding = f.age < f.hideUntil;
        if (f.traveller && !resting && f.target < 0 && f.destination < 0 && f.age >= f.visitAt) {
            f.visitAt = f.age+int(hz*r.range(4,9));
            const int destination = chooseGroup(f,count,f.period-f.age);
            if (destination >= 0) visit(f,destination);
        }
        Point company{};
        if (f.destination >= 0) {
            const auto& member = fliers[f.destination];
            // Track the local centre as neighbours arrive or peel off.
            // Weight by proximity so crossing the boundary cannot jerk the aim.
            Point drift{};
            float weights = 1;
            for (int j = 0; j < count; ++j) {
                const auto& other = fliers[j];
                if (j == i || j == f.destination || other.traveller || other.age < 0 || other.age < other.hideUntil) continue;
                const Point offset = separation(member,other);
                const float weight = ease(1-squared(offset)/(16*16))
                                   * ease(std::min(other.age,other.period-other.age)*dt*.25f);
                drift = drift+offset*weight;
                weights += weight;
            }
            company = separation(f,member)+drift*(1/weights);
            if (resting) {
                // Leave each arrival room to drift with its new companions.
                company = company+Point{2.1f*std::sin(f.phase),2.1f*std::cos(f.phase)};
                if (squared(company) < 5*5) f.visitEnd = std::min(f.visitEnd,f.age+5*hz);
            }
            if ((!resting && squared(company) < 5*5) || f.age >= f.visitEnd ||
                member.period-member.age < 4*hz || member.age < member.hideUntil) {
                f.destination = -1;
                f.visitAt = f.age+int(hz*r.range(12,23));
                if (resting) f.restUntil = f.age+2*hz;
                f.direction = member.velocity.y > 0 ? 1.f : -1.f;
                f.turnAt = f.position.y+f.direction*r.range(28,52);
                f.remaining = 0;
            } else if (std::abs(company.y) > 3) {
                f.direction = company.y > 0 ? 1.f : -1.f;
            }
        }
        // Hold a bearing over several changes of pace and lateral drift.
        // A long run needs a clear stretch, including the camera's travel.
        if (racing && f.age == f.runAt && f.duration >= 20*hz) {
            f.direction = ahead < 101 ? 1.f : -1.f;
            f.turnAt = f.position.y+f.direction*120;
        }
        if (!resting && f.destination < 0 && ((!racing && f.direction*(f.position.y-f.turnAt) >= 0) ||
            (f.direction < 0 && ahead < 17+4*f.hue) ||
            (f.direction > 0 && ahead > (racing ? 163 : 103)-8*f.hue))) {
            f.direction = -f.direction;
            f.turnAt = f.position.y+f.direction*r.range(32,64);
            f.remaining = 0;
        }
        if (f.hideUntil > 0 && f.age == f.hideUntil) {
            f.setback = r.range(9,15);
            f.speed = r.range(1.7f,2.25f);
            f.remaining = 9*hz;
        } else if (--f.remaining <= 0) {
            const float choice = r.next();
            const bool beach = choice > .93f;
            f.setback = beach ? r.range(1,4) : choice > .76f ? r.range(19,26) : r.range(8,16);
            f.lift = beach ? r.range(.88f,1.35f) : r.range(1.05f,1.97f);
            f.speed = beach ? 2.65f : f.pace*r.range(.78f,1.23f);
            f.remaining = int(hz*r.range(6,12));
        }

        // A passing flier can take off after a neighbour as it breaks into a run.
        if (runs && !resting && !f.leader && f.target < 0 && f.destination < 0 && f.age > 4*hz && ahead > 18 && ahead < 150) {
            float nearest = 10*10;
            for (int k = 0; k < runs; ++k) {
                const int j = starts[k];
                const auto& other = fliers[j];
                if (std::min(other.period-other.age,f.period-f.age) < other.duration+4*hz) continue;
                const float d2 = squared(separation(f,other));
                if (d2 < nearest && r.next() < .82f) {
                    nearest = d2;
                    f.target = j;
                    f.delay = 8+int(7*r.next());
                }
            }
        }

        const float phase = f.phase+f.age*dt*(.81f+.26f*f.pace);
        const float sway = std::sin(phase), bob = std::sin(phase*1.43f);
        // Steer towards the contour ahead, never back to a fixed waypoint.
        const float lead = hiding ? 0.f : f.direction*(3.7f+1.4f*f.pace);
        float x, ground;
        Coast::plantRoot(f.origin+f.position.y+lead,f.setback,x,ground);
        float speed = f.speed*(.94f+.14f*std::sin(.63f*phase));
        float lift = f.lift+.21f*bob+.09f*sway;
        const float run = racing ? surge((f.age-f.runAt)*dt,f.duration*dt) : 0;
        speed = std::lerp(speed,std::max(3.65f,speed+.95f)+.54f*sway+.31f*bob,run);
        Point desired = {.37f*(x-f.position.x)+(.62f+run*1.24f)*sway,f.direction*speed};
        float response = 2.35f+run;
        if (hiding) {
            desired = {.65f*(x-f.position.x)+.48f*sway,.82f*f.direction};
        } else if (f.destination >= 0) {
            // Follow the coastline en route and curve into the group.
            const float approach = ease(1-std::abs(company.y)/20);
            speed = (resting ? 2.85f : 3.65f)+.45f*bob;
            desired.y = f.direction*speed;
            Point steer = company;
            if (resting) {
                const float nearGroup = ease(1-squared(company)/100);
                steer = company*.79f+fliers[f.destination].velocity*nearGroup;
                steer = steer+Point{.48f*sway,.35f*bob};
            }
            desired = desired+(limitSpeed(steer,speed)-desired)*approach;
        } else if (f.target >= 0) {
            const auto& leader = fliers[f.target];
            const int elapsed = leader.age-leader.runAt-f.delay;
            if (elapsed >= 0 && elapsed < leader.duration) {
                const auto& foot = leader.trail[(leader.age-f.delay)%history];
                const float catchUp = surge(elapsed*dt,leader.duration*dt);
                Point error = foot.position-f.position;
                error.y += relative(leader.origin,f.origin);
                // Follow the delayed tangent, correcting cross-track error
                // gradually. Independent drift keeps the paths slightly apart.
                const Point follow = foot.velocity+error*1.7f+Point{.65f*sway,.47f*bob};
                desired = desired+(follow-desired)*catchUp;
                speed = std::lerp(speed,5.08f+.48f*bob,catchUp);
                lift = std::lerp(lift,foot.clearance+.22f*sway,catchUp);
                response += 2.4f*catchUp;
            }
        }
        f.velocity = f.velocity+(limitSpeed(desired,speed)-f.velocity)*(dt*response);
        Coast::avoidTrees(grove,f.origin,f.height,f.position,f.velocity);
        f.velocity = limitSpeed(f.velocity,resting ? std::max(speed,3.2f) : speed);
        f.position = f.position+f.velocity*dt;
        // Fade both core and spill only as the flier actually enters the
        // understory. A blocked path must not make it vanish in the open.
        const float cover = hiding ? ease((f.position.x-x+f.setback-18)/13) : 0;
        f.cover += std::clamp(cover-f.cover,-dt*.26f,dt*.48f);
        const float floor = Coast::groundHeight(f.origin+f.position.y,f.position.x);
        const float target = floor+lift;
        f.height = std::clamp(f.height+dt*std::clamp(target-f.height,-1.4f,1.4f),floor+low,floor+high);
    }
}

int WispFlight::advance(WispField& field, Vegetation& grove, double seconds, uint32_t seed,
                        float along, float daylight) {
    Random layout{seed^0xad1f760bu};
    layout.next();
    const int total = 4+int(9*layout.next());
    const auto target = int64_t(seconds*hz);
    // Bound the warm-up for a seek independently of the requested time.
    if (tick < 0 || target < tick || target-tick > 3*maxAge) {
        tick = target-3*maxAge;
        for (int i = 0; i < total; ++i) {
            auto& f = fliers[i];
            f.period = maxAge-int(layout.next()*10*hz);
            const int shift = int((i+layout.next())*f.period/total);
            const int phase = int((tick+1+shift)%f.period);
            const int untilBirth = (f.period-phase)%f.period;
            f.age = -untilBirth-1;
        }
    }
    // On a seek the earliest turns can be behind the current grove. Cache
    // the trees at the start of the replay before advancing to the camera.
    if (target-tick > 30*hz) Coast::prepareGrove(grove,seed,float(flightRoute(double(tick)/hz,seed)));
    while (tick < target) {
        ++tick;
        move(total,seed,grove);
    }
    const float t = float(seconds*hz-double(target));
    for (int i = 0; i < total; ++i) {
        const auto& f = fliers[i];
        const Point p = f.previous+(f.position-f.previous)*t;
        const float age = f.age+t;
        const float fade = ease(std::min(age,f.period-age)*dt*.24f);
        const float phase = f.phase+age*dt*(.88f+.44f*f.hue);
        const float power = fade*(1-f.cover)*(1-.66f*daylight)
                          * (.88f+.09f*std::sin(phase*2)+.03f*std::sin(phase*5));
        auto& light = field.lights[i];
        light = {p.x,std::lerp(f.lastHeight,f.height,t),relative(f.origin,along)+p.y,power,
                 f.pink ? 1.f : .032f+.044f*f.hue,
                 f.pink ? .055f+.055f*f.hue : .24f+.21f*f.hue,
                 f.pink ? .34f+.22f*f.hue : 1.f,phase};
        // Conservative support for the six-metre falloff in the vertex shaders.
        const int first = std::max(0,int(std::floor((light.z+2)/8)));
        const int last = std::min(WispField::stripCount-1,int(std::floor((light.z+14)/8)));
        for (int j = first; j <= last; ++j) field.strips[j] |= 1u<<i;
    }
    return total;
}
