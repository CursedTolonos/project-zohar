"""FFmpeg video filters for the reframed dialogue shots."""
import av

class Dialogue:
    def __init__(self, us, jp):
        graph = self.graph = av.filter.Graph()
        self.a = graph.add_buffer(template=us)
        self.b = graph.add_buffer(template=jp)
        self.sink = graph.add("buffersink")
        split = graph.add("split","3")
        self.b.link_to(split)
        def band(node,index=0):
            crop = graph.add("crop","512:120:0:320")
            node.link_to(crop,index)
            return crop
        letters = band(self.a)
        backdrop = graph.add("gblur","sigma=9:steps=2")
        band(split,1).link_to(backdrop)
        # Keep the original English lettering over a soft caption background.
        ink = "if(between(Y,27,74),clip((A-115)*1.95,0,235),0)"
        blend = graph.add("blend",f"c0_expr='max({ink},16+0.47*(B-16))':c1_expr='128+0.47*(B-128)':c2_expr='128+0.47*(B-128)'")
        letters.link_to(blend)
        backdrop.link_to(blend,0,1)
        w = "clip(min(Y/26,(119-Y)/22),0,1)"
        wc = w.replace("Y","(2*Y)")
        edge = graph.add("blend",":".join(f"c{k}_expr='B+(A-B)*{weight}'" for k,weight in enumerate((w,wc,wc))))
        blend.link_to(edge)
        band(split,2).link_to(edge,0,1)
        overlay = graph.add("overlay","0:320")
        split.link_to(overlay)
        edge.link_to(overlay,0,1)
        overlay.link_to(self.sink)
        graph.configure()

    def frame(self, us, jp):
        self.a.push(us)
        self.b.push(jp)
        return self.sink.pull()
