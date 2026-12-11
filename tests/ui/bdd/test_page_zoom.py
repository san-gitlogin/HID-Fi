import pytest
from pytest_bdd import given, scenarios, then, when

pytestmark = pytest.mark.ui
scenarios("features/page_zoom.feature")

# A stand-in for the browser's visual viewport: Chromium headless never zooms, so a page zoomed in is said here.
VV = """(()=>{const l={};const vv={scale:2,width:195,height:422,offsetLeft:0,offsetTop:0,pageLeft:0,pageTop:0,
  addEventListener:(e,f)=>{(l[e]=l[e]||[]).push(f);},removeEventListener:()=>{}};
  window.__vvSet=s=>{vv.scale=s;(l.resize||[]).forEach(f=>f());};
  window.__metaSeen=[];
  Object.defineProperty(window,'visualViewport',{configurable:true,get:()=>vv});
  new MutationObserver(()=>{const m=document.querySelector('meta[name=viewport]');if(m)window.__metaSeen.push(m.content);})
    .observe(document,{subtree:true,attributes:true,attributeFilter:['content']});})();"""


@given("this phone's page is zoomed in")
def zoomed(ctx):
    ctx["init"].append(VV)


@then('the page offers "Zoomed in - tap to reset"')
def offers(ctx):
    ctx["ui"].page.wait_for_function("()=>{const b=document.querySelector('.zoomout');return b&&b.textContent==='Zoomed in - tap to reset';}", timeout=4000)


@when("I tap the zoom reset")
def tap_reset(ctx):
    ctx["ui"].page.evaluate("document.querySelector('.zoomout').click()")
    ctx["ui"].idle(200)


@then("the page asks the browser to fit the screen again")
def fits(ctx):
    seen = ctx["ui"].page.evaluate("window.__metaSeen")
    assert any("maximum-scale=1" in s and "initial-scale=1" in s for s in seen), seen


@when("the page is zoomed back out")
def zoom_out(ctx):
    ctx["ui"].page.evaluate("window.__vvSet(1)")
    ctx["ui"].idle(150)


@then("the zoom reset is gone")
def gone(ctx):
    assert ctx["ui"].page.evaluate("!document.querySelector('.zoomout')")
