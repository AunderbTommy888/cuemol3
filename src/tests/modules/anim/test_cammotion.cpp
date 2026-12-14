#include <gtest/gtest.h>
#include <common.h>

#include <qsys/Camera.hpp>
#include <qsys/Scene.hpp>
#include <qsys/SceneManager.hpp>
#include <qsys/anim/AnimMgr.hpp>

#include "anim/CamMotion.hpp"

// A camera motion carries the view distance along with the slab: a camera
// saved on a deep structure stands farther back, and a slab moved there
// without the distance would be cut off at the camera.
TEST(CamMotion, DistanceFollowsTheDestinationCamera)
{
    qsys::ScenePtr pScene = qsys::SceneManager::getInstance()->createScene();

    qsys::CameraPtr pDest(MB_NEW qsys::Camera());
    pDest->setCamDist(600.0);
    pDest->setSlabDepth(1200.0);
    pScene->setCamera("far", pDest);

    qsys::AnimMgr mgr;
    mgr.setTgtSceneID(pScene->getUID());
    qsys::CameraPtr pWork(MB_NEW qsys::Camera());
    pWork->setCamDist(200.0);
    pWork->setSlabDepth(100.0);
    mgr.setWorkCam(pWork);

    anim::CamMotion motion;
    motion.setDestCamName("far");
    motion.setAbsStart(0);
    motion.setAbsEnd(1000);

    motion.onStart(0, &mgr);
    motion.onTimer(500, &mgr);
    EXPECT_NEAR(mgr.getWorkCam()->getCamDist(), 400.0, 1e-9);
    EXPECT_NEAR(mgr.getWorkCam()->getSlabDepth(), 650.0, 1e-9);

    motion.onTimerPost(1000, &mgr);
    EXPECT_DOUBLE_EQ(mgr.getWorkCam()->getCamDist(), 600.0);
    EXPECT_DOUBLE_EQ(mgr.getWorkCam()->getSlabDepth(), 1200.0);

    qsys::SceneManager::getInstance()->destroyScene(pScene->getUID());
}
